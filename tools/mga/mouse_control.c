#include "mouse_control.h"

#include <math.h>
#include <string.h>

/* Pad buttons. */
#define PAD_UP 0x0010u
#define PAD_RIGHT 0x0020u
#define PAD_DOWN 0x0040u
#define PAD_LEFT 0x0080u
#define PAD_L 0x0100u
#define PAD_R 0x0200u
#define PAD_CIRCLE 0x2000u
#define PAD_CROSS 0x4000u

/* Static addresses in mgp_main. */
#define GAME_CTX_PTR 0x089a91b8u
#define MODE_FLAGS 0x089c939cu
#define MODAL_WORDS 0x089c0df8u
#define CAMERA0 0x089e17b0u

#define MODE_PAD_BLOCK 0xba000000u
#define UNIT_ACTING 0x40000000u     /* it is this unit's turn */
#define UNIT_LOCKED 0x00200000u

enum {
    STATE_HAND = 2,
    STATE_EQUIP = 5,        /* equipment slot */
    STATE_MOVE = 6,
    STATE_FACING = 7,
    STATE_COMMAND = 8,
    STATE_ATTACK = 10,      /* target of a weapon */
    STATE_DISCARD = 12,     /* pick two cards, then OK */
    STATE_THROW = 14,       /* target cell */
    STATE_EFFECT = 16,      /* target of any other card */
    STATE_GIVE = 20,        /* pick two cards, then OK */
};

/* A press and the gap after it last until the game has read the pad twice: slow scenes read it
 * less than once per four vblanks, and the game only looks at the oldest sample of each read.
 * The D-pad does not repeat within PLAY_SAMPLES; PLAY_MAX is for a game that stops reading. */
enum { PLAY_SAMPLES = 4, PLAY_READS = 2, PLAY_MAX = 60 };
enum { MAX_TRIES = 3, MAX_IDLE = 300, MAX_WHEEL = 6 };

enum { MAX_MENUS = 64, MAX_HAND = 6, MAX_CELLS = 127, MAX_ROWS = 8, MAX_TARGETS = 16 };

/* Stance list rows, static in mgp_main: {s32 row or -1, u32 id, ...}, id < 0 ends it. */
#define STANCE_ROWS 0x08943728u
#define STANCE_STRIDE 0x1cu

/* Item flags of a command list. */
#define ITEM_HIDDEN 2u
#define ITEM_ENABLED 4u
#define ROW_HEIGHT 18.0f

#define UNREACHABLE 0xffffu

typedef struct Cell {
    uint32_t address;
    int8_t x, level, z;
    uint16_t corners;   /* four 4-bit heights above level: (0,0) (1,0) (0,1) (1,1) */
    uint16_t cost;      /* steps from the cursor, UNREACHABLE when out of range */
} Cell;

/* A vertical text list: the stance list or the command list. */
typedef struct RowList {
    uint32_t id;            /* 0 = no list, or its layout is not known */
    const char *widget;     /* the layout that draws it */
    int count;
    int selected;           /* -1 when the selection is not on a visible row */
    int enabled[MAX_ROWS];
    float left, top, width; /* where the game draws it, 480x272 */
} RowList;

typedef struct Point { float x, y; } Point;

/* An attack candidate, on screen in 480x272 units of the 3D frame. */
typedef struct Target {
    uint32_t address;       /* the game's target object */
    int visible;
    Point low, high;
    float radius;
} Target;

typedef struct Snapshot {
    int has_menu;
    int blocked;        /* a dialogue or another modal screen has the pad */
    int accepts;        /* the current state reads the pad now */
    int state;
    int substate;
    uint16_t yaw;
    int overhead;
    uint32_t menu, unit;
    /* hand */
    int hand_count;
    int hand_index;
    int option;
    int option_rows;
    int usable[MAX_HAND];
    int picks;          /* cards picked so far when discarding or giving */
    /* move */
    uint32_t cursor, unit_cell;
    int path_length;
    int facing;
    int cell_count;
    Cell cells[MAX_CELLS];
    RowList list;
    /* attack */
    int target_count;
    int target_index;
    Target targets[MAX_TARGETS];
} Snapshot;

typedef struct Reader {
    const MgaMouseHost *host;
    int failed;
} Reader;

static uint32_t rd(Reader *r, uint32_t address, uint32_t size) {
    uint8_t bytes[4] = {0};
    if (!r->host->read(r->host->context, address, bytes, size)) r->failed = 1;
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
           (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static uint32_t rd32(Reader *r, uint32_t address) { return rd(r, address, 4); }
static uint16_t rd16(Reader *r, uint32_t address) { return (uint16_t)rd(r, address, 2); }
static uint8_t rd8(Reader *r, uint32_t address) { return (uint8_t)rd(r, address, 1); }

static void read_cell(Reader *r, uint32_t address, Cell *cell) {
    cell->address = address;
    cell->x = (int8_t)rd8(r, address);
    cell->level = (int8_t)rd8(r, address + 1u);
    cell->z = (int8_t)rd8(r, address + 2u);
    cell->corners = rd16(r, address + 4u);
}

static int find_player_menu(Reader *r, uint32_t ctx, Snapshot *snap) {
    uint32_t menu = rd32(r, ctx + 0x40u);
    for (int i = 0; i < MAX_MENUS && menu && !r->failed; i++) {
        uint32_t unit = rd32(r, menu + 0x50u);
        /* unit+0x5c is its side, 0 = the player's */
        if (unit && !rd8(r, unit + 0x5cu) && (rd32(r, unit + 0x828u) & UNIT_ACTING)) {
            snap->menu = menu;
            snap->unit = unit;
            return 1;
        }
        menu = rd32(r, menu + 0x4cu);
    }
    return 0;
}

/* The states that show the hand and move its cursor with LEFT and RIGHT. */
static int hand_is_open(int state) {
    return state == STATE_HAND || state == STATE_DISCARD || state == STATE_GIVE;
}

static int state_accepts(Reader *r, uint32_t ctx, const Snapshot *snap) {
    uint32_t menu = snap->menu, unit = snap->unit;
    if ((rd32(r, unit + 0x828u) & UNIT_LOCKED) && (rd32(r, ctx + 0x2bcu) & 1u)) return 0;
    if (hand_is_open(snap->state)) {
        uint32_t widget = rd32(r, menu + 0x490u);
        uint32_t phase = widget ? rd32(r, widget + 0x1c0u) : 1u;
        if (phase != 0u && phase != 3u && phase != 9u) return 0;
        if (snap->state == STATE_DISCARD) return 1;
        if (snap->state == STATE_GIVE) return snap->substate == 1;
        return rd32(r, menu + 0x4a8u) != 0u && snap->substate < 1 &&
               rd16(r, unit + 0x2ecu) == 0u && !snap->overhead;
    }
    if (snap->state == STATE_MOVE) {
        uint32_t marker = rd32(r, unit + 0xc60u);
        uint32_t phase = marker ? rd32(r, marker + 0x138u) : 1u;
        return phase == 0u || phase == 3u || phase == 4u;
    }
    if (snap->state == STATE_FACING)   /* 0 facing, 1 stance; then the unit walks */
        return snap->substate == 0 || snap->substate == 1;
    if (snap->state == STATE_COMMAND) return rd32(r, menu + 0x4a8u) == 0u;
    if (snap->state == STATE_ATTACK || snap->state == STATE_EFFECT)   /* 1 = accepted */
        return snap->substate == 0;
    return 1;
}

static int load_view(const MgaMouseHost *host, float matrix[16]) {
    Reader r = {host, 0};
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t bits = rd32(&r, CAMERA0 + 0xc0u + 4u * i);
        memcpy(&matrix[i], &bits, sizeof(bits));
    }
    return !r.failed;
}

/* World point to frame position (0..1); 0 when it is behind the camera. The matrix already
 * holds the widescreen projection. */
static int project(const float m[16], float x, float y, float z, Point *out) {
    float cx = m[0] * x + m[4] * y + m[8] * z + m[12];
    float cy = m[1] * x + m[5] * y + m[9] * z + m[13];
    float cw = m[3] * x + m[7] * y + m[11] * z + m[15];
    if (!(cw > 1.0f)) return 0;
    out->x = (cx / cw + 1.0f) * 0.5f;
    out->y = (1.0f - cy / cw) * 0.5f;
    return 1;
}

static const Cell *find_cell(const Snapshot *snap, uint32_t address) {
    for (int i = 0; i < snap->cell_count; i++)
        if (snap->cells[i].address == address) return &snap->cells[i];
    return NULL;
}

static float rdf(Reader *r, uint32_t address) {
    uint32_t bits = rd32(r, address);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static float frame_distance(Point a, Point b) {
    float dx = (a.x - b.x) * 480.0f, dy = (a.y - b.y) * 272.0f;
    return sqrtf(dx * dx + dy * dy);
}

/* The candidates of an attack: units and map objects. Each covers a line from below its centre
 * to the point the game's marker sits on, about half a cell wide. */
static void read_targets(Reader *r, Snapshot *snap) {
    float m[16];
    int count = rd8(r, snap->menu + 0x450u), have_view = load_view(r->host, m);
    snap->target_index = rd8(r, snap->menu + 0x451u);
    if (count > MAX_TARGETS || snap->target_index >= count) return;
    snap->target_count = count;
    for (int i = 0; i < count && !r->failed; i++) {
        Target *target = &snap->targets[i];
        uint32_t object = rd32(r, snap->menu + 0x1f0u + 0x28u * (uint32_t)i);
        int is_unit = rd8(r, object + 4u) == 0u;
        uint32_t base = is_unit ? rd32(r, object + 8u) + 0xa10u : object + 0x10u;
        float x = rdf(r, base) + rdf(r, object + 0x40u);
        float y = rdf(r, base + 4u) + rdf(r, object + 0x44u);
        float z = rdf(r, base + 8u) + rdf(r, object + 0x48u);
        float top = y + rdf(r, object + 0x24u);
        Point centre, side;
        target->address = object;
        target->visible = have_view && project(m, x, y, z, &centre) &&
                          project(m, x, is_unit ? y - 1000.0f : y, z, &target->low) &&
                          project(m, x, top, z, &target->high);
        if (!target->visible) continue;
        target->radius = 8.0f;
        for (int axis = 0; axis < 2; axis++) {
            float reach;
            if (!project(m, x + (axis ? 0.0f : 800.0f), y, z + (axis ? 800.0f : 0.0f), &side))
                continue;
            reach = frame_distance(centre, side);
            if (reach > target->radius) target->radius = reach;
        }
    }
}

/* The stance list hangs on the cursor marker, which floats above the target cell. */
static void read_stance_list(Reader *r, Snapshot *snap) {
    const Cell *cell = find_cell(snap, snap->cursor);
    RowList *list = &snap->list;
    float m[16], height;
    Point marker;
    int count = 0;
    if (!cell || !load_view(r->host, m)) return;
    for (uint32_t i = 0; i < 16u; i++) {
        uint32_t entry = STANCE_ROWS + STANCE_STRIDE * i;
        int row;
        if ((int32_t)rd32(r, entry + 4u) < 0) break;
        row = (int32_t)rd32(r, entry);
        if (row >= count) count = row + 1;
    }
    if (count < 1 || count > MAX_ROWS) return;
    height = (float)cell->level + 0.25f * (float)((cell->corners & 15) + (cell->corners >> 4 & 15) +
                                                  (cell->corners >> 8 & 15) + (cell->corners >> 12));
    if (!project(m, ((float)cell->x + 0.5f) * 2000.0f, height * 1000.0f + 1200.0f,
                 ((float)cell->z + 0.5f) * 2000.0f, &marker))
        return;
    list->count = count;
    list->selected = (int32_t)rd32(r, snap->menu + 0x4b0u);
    if (list->selected < 0 || list->selected >= count) list->selected = -1;
    for (int i = 0; i < count; i++) list->enabled[i] = 1;
    list->left = marker.x * 480.0f + 24.0f;
    list->top = marker.y * 272.0f - 10.6f;
    list->width = 79.0f;
    list->widget = "lay_posture";
    list->id = STANCE_ROWS;
}

/* Reads one level of the command list. Returns the selected item's address, 0 on bad data. */
static uint32_t read_command_level(Reader *r, uint32_t object, RowList *list) {
    int count = rd16(r, object), selected = (int16_t)rd16(r, object + 8u);
    uint32_t items = rd32(r, object + 0xcu);
    list->count = 0;
    list->selected = -1;
    if (r->failed || count < 1 || count > MAX_ROWS || selected < 0 || selected >= count) return 0;
    for (int i = 0; i < count; i++) {
        uint32_t flags = rd32(r, items + 0x10u * (uint32_t)i + 4u);
        if (flags & ITEM_HIDDEN) continue;
        if (i == selected) list->selected = list->count;
        list->enabled[list->count++] = (flags & ITEM_ENABLED) != 0u;
    }
    list->id = object;
    return items + 0x10u * (uint32_t)selected;
}

/* Four rows, or five with the unit against a wall; both start at the same height. */
static void read_command_list(Reader *r, Snapshot *snap) {
    RowList *list = &snap->list;
    uint32_t object = rd32(r, snap->menu + 0x1a0u);
    uint32_t flags = rd16(r, object + 2u);
    uint32_t item = read_command_level(r, object, list);
    list->widget = "lay_sysmenu";
    list->left = 0.0f;
    list->top = 61.0f;
    list->width = 150.0f;
    if (!item) list->id = 0;
    if (flags & 1u) {
        /* The submenu opens beside the row it belongs to. */
        int row = list->selected;
        uint32_t child = item ? rd32(r, item + 0xcu) : 0u;
        int known = list->id != 0u && row >= 0;
        list->id = 0;
        flags = child ? rd16(r, child + 2u) : 6u;
        if (known && child && read_command_level(r, child, list)) {
            list->left = 145.0f;
            list->top = 61.0f + ROW_HEIGHT * (float)row;
            list->width = 149.0f;
        }
    }
    if (flags & 6u) snap->accepts = 0;
}

/* Returns 0 when guest memory does not hold a consistent menu. */
static int take_snapshot(const MgaMouseHost *host, Snapshot *snap) {
    Reader r = {host, 0};
    uint32_t ctx = rd32(&r, GAME_CTX_PTR);
    memset(snap, 0, sizeof(*snap));
    if (r.failed || !ctx) return 0;

    snap->blocked =
        ((rd32(&r, MODE_FLAGS) | rd32(&r, MODE_FLAGS + 4u)) & MODE_PAD_BLOCK) != 0u ||
        (rd32(&r, ctx + 0x2bcu) & 0x200u) != 0u ||
        rd32(&r, MODAL_WORDS) != 0u || rd32(&r, MODAL_WORDS + 4u) != 0u;
    if (r.failed || !find_player_menu(&r, ctx, snap)) return 0;

    snap->state = (int16_t)rd16(&r, snap->menu + 0x124u);
    snap->substate = (int16_t)rd16(&r, snap->menu + 0x454u);
    snap->yaw = rd16(&r, ctx + 0x90u);
    snap->overhead = (rd32(&r, ctx + 0x230u) & 3u) != 0u;
    snap->accepts = !snap->blocked && state_accepts(&r, ctx, snap);

    if (hand_is_open(snap->state)) {
        uint32_t hand = rd32(&r, snap->unit + 0x9cu);
        uint32_t widget = rd32(&r, snap->menu + 0x490u);
        snap->hand_count = (int16_t)rd16(&r, snap->unit + 0x98u);
        if (snap->hand_count < 0 || snap->hand_count > MAX_HAND) return 0;
        snap->hand_index = (int8_t)rd8(&r, snap->menu + 0x1a4u);
        if (snap->state == STATE_HAND) {
            snap->option = rd8(&r, snap->menu + 0x1a5u);
            snap->option_rows = widget ? (int16_t)rd16(&r, widget + 0x1d0u) : 0;
        } else {
            snap->picks = rd8(&r, snap->menu + 0x452u);
        }
        for (int i = 0; i < snap->hand_count; i++)
            snap->usable[i] = rd16(&r, hand + 4u * (uint32_t)i + 2u) == 1u;
    } else if (snap->state == STATE_MOVE || snap->state == STATE_FACING) {
        uint32_t list = rd32(&r, snap->menu + 0x1bcu);
        int count = (int8_t)rd8(&r, snap->menu + 0x1c5u);
        if (count < 0) return 0;
        snap->cursor = rd32(&r, snap->menu + 0x1c8u);
        snap->unit_cell = rd32(&r, snap->unit + 0xa3cu);
        snap->path_length = (int8_t)rd8(&r, snap->menu + 0x1c6u);
        snap->facing = rd8(&r, snap->menu + 0x1ceu) & 3;
        snap->cell_count = count;
        for (int i = 0; i < count && !r.failed; i++) {
            uint32_t entry = rd32(&r, list + 4u * (uint32_t)(count + i));
            read_cell(&r, rd32(&r, list + 4u * (uint32_t)i), &snap->cells[i]);
            snap->cells[i].cost = rd16(&r, entry + 10u);
        }
        if (snap->state == STATE_FACING && snap->substate == 1) read_stance_list(&r, snap);
    } else if (snap->state == STATE_COMMAND) {
        read_command_list(&r, snap);
    } else if (snap->state == STATE_ATTACK || snap->state == STATE_EFFECT) {
        read_targets(&r, snap);
    } else if (snap->state == STATE_THROW) {
        /* The only cell of interest is the one under the cursor; 0 until it is set. */
        snap->cursor = rd32(&r, snap->menu + 0x4a8u);
        if (snap->cursor && snap->substate > 0) {
            read_cell(&r, snap->cursor, &snap->cells[0]);
            snap->cell_count = 1;
        }
    }
    snap->has_menu = !r.failed;
    return snap->has_menu;
}

/* ---- geometry -------------------------------------------------------------------------- */

/* The hand is an authored layout: six slots, the selected card raised, and its one or two
 * options beside it (to the left of the last slot). */
static float card_left(int slot) { return 24.5f + 73.6f * (float)slot; }

static int hit_card(const Snapshot *snap, float x, float y) {
    for (int i = 0; i < snap->hand_count; i++) {
        float left = card_left(i);
        float top = i == snap->hand_index ? 201.0f : 222.0f;
        if (x >= left && x < left + 64.0f && y >= top && y < 272.0f) return i;
    }
    return -1;
}

static int hit_option(const Snapshot *snap, float x, float y) {
    float left = card_left(snap->hand_index) + (snap->hand_index < 5 ? 67.0f : -79.0f);
    int row;
    if (x < left || x >= left + 76.0f || y < 201.0f || y >= 236.0f) return -1;
    row = y >= 218.0f;
    return row < snap->option_rows ? row : -1;
}

static int cell_corner(const float m[16], const Cell *cell, int dx, int dz, Point *out) {
    int height = cell->level + (cell->corners >> (4 * (dx + 2 * dz)) & 15);
    return project(
        m, (float)(cell->x + dx) * 2000.0f, (float)height * 1000.0f,
        (float)(cell->z + dz) * 2000.0f, out);
}

static float cross(Point a, Point b, float x, float y) {
    return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
}

static int in_triangle(Point a, Point b, Point c, float x, float y) {
    float d1 = cross(a, b, x, y), d2 = cross(b, c, x, y), d3 = cross(c, a, x, y);
    return (d1 >= 0.0f && d2 >= 0.0f && d3 >= 0.0f) ||
           (d1 <= 0.0f && d2 <= 0.0f && d3 <= 0.0f);
}

static const Cell *hit_cell(const MgaMouseHost *host, const Snapshot *snap, float u, float v) {
    const Cell *best = NULL;
    float m[16];
    if (!load_view(host, m)) return NULL;
    for (int i = 0; i < snap->cell_count; i++) {
        const Cell *cell = &snap->cells[i];
        Point a, b, c, d;
        if (!cell_corner(m, cell, 0, 0, &a) || !cell_corner(m, cell, 1, 0, &b) ||
            !cell_corner(m, cell, 0, 1, &c) || !cell_corner(m, cell, 1, 1, &d))
            continue;
        if (!in_triangle(a, b, c, u, v) && !in_triangle(b, d, c, u, v)) continue;
        /* Where cells overlap on screen, the higher one hides the lower one. */
        if (!best || cell->level > best->level) best = cell;
    }
    return best;
}

/* The candidate closest to the pointer, or -1 when it points at none of them. */
static int hit_target(const Snapshot *snap, float u, float v) {
    Point pointer = {u, v};
    float best = 1.0f;
    int hit = -1;
    for (int i = 0; i < snap->target_count; i++) {
        const Target *target = &snap->targets[i];
        float ax, ay, bx, by, along, length, distance;
        Point nearest;
        if (!target->visible) continue;
        ax = (target->high.x - target->low.x) * 480.0f;
        ay = (target->high.y - target->low.y) * 272.0f;
        bx = (u - target->low.x) * 480.0f;
        by = (v - target->low.y) * 272.0f;
        length = ax * ax + ay * ay;
        along = length > 0.0f ? (ax * bx + ay * by) / length : 0.0f;
        along = along < 0.0f ? 0.0f : along > 1.0f ? 1.0f : along;
        nearest.x = target->low.x + along * (target->high.x - target->low.x);
        nearest.y = target->low.y + along * (target->high.y - target->low.y);
        distance = frame_distance(pointer, nearest) / target->radius;
        if (distance < best) {
            best = distance;
            hit = i;
        }
    }
    return hit;
}

/* Facing 0..3 = +z, +x, -z, -x. */
static const int8_t s_facing_dx[4] = {0, 1, 0, -1};
static const int8_t s_facing_dz[4] = {1, 0, -1, 0};

/* The facing whose on-screen direction is closest to the pointer, or -1. */
static int pointed_facing(
    const MgaMouseHost *host, const Snapshot *snap, float u, float v) {
    const Cell *cell = find_cell(snap, snap->cursor);
    float m[16], best = 0.0f;
    Point center;
    int facing = -1;
    float x, y, z;
    if (!cell || !load_view(host, m)) return -1;
    x = ((float)cell->x + 0.5f) * 2000.0f;
    y = (float)cell->level * 1000.0f;
    z = ((float)cell->z + 0.5f) * 2000.0f;
    if (!project(m, x, y, z, &center)) return -1;
    for (int i = 0; i < 4; i++) {
        Point tip;
        float dx, dy, px, py, length, score;
        if (!project(m, x + 1000.0f * s_facing_dx[i], y, z + 1000.0f * s_facing_dz[i], &tip))
            continue;
        dx = (tip.x - center.x) * 480.0f;
        dy = (tip.y - center.y) * 272.0f;
        px = (u - center.x) * 480.0f;
        py = (v - center.y) * 272.0f;
        length = sqrtf(dx * dx + dy * dy) * sqrtf(px * px + py * py);
        if (length < 1.0f) continue;
        score = (dx * px + dy * py) / length;
        if (score > best) {
            best = score;
            facing = i;
        }
    }
    return facing;
}

/* D-pad button that moves the grid cursor by (dx, dz) under the current camera. */
static uint32_t pad_for_delta(const Snapshot *snap, int dx, int dz) {
    static const uint32_t buttons[4] = {PAD_UP, PAD_RIGHT, PAD_DOWN, PAD_LEFT};
    int quadrant = snap->overhead ? 2 : snap->yaw >> 14;
    for (int i = 0; i < 4; i++) {
        int lr = (buttons[i] == PAD_LEFT) - (buttons[i] == PAD_RIGHT);
        int ud = (buttons[i] == PAD_UP) - (buttons[i] == PAD_DOWN);
        int x = quadrant == 0 ? lr : quadrant == 1 ? ud : quadrant == 2 ? -lr : -ud;
        int z = quadrant == 0 ? ud : quadrant == 1 ? -lr : quadrant == 2 ? -ud : lr;
        if (x == dx && z == dz) return buttons[i];
    }
    return 0;
}

/* ---- path planning --------------------------------------------------------------------- */

static int edge_blocked(const MgaMouse *mouse, uint32_t from, uint32_t to) {
    for (int i = 0; i < mouse->blocked_count; i++)
        if (mouse->blocked[i][0] == from && mouse->blocked[i][1] == to) return 1;
    return 0;
}

/* Walks back from the target over falling step costs. The costs are the game's own distances
 * from the cursor, so this finds a shortest path; edges the game has refused are skipped. */
static const Cell *first_step(
    const MgaMouse *mouse, const Snapshot *snap, const Cell *cell, uint8_t *visited) {
    for (int i = 0; i < snap->cell_count; i++) {
        const Cell *prev = &snap->cells[i];
        const Cell *step;
        int distance = (prev->x > cell->x ? prev->x - cell->x : cell->x - prev->x) +
                       (prev->z > cell->z ? prev->z - cell->z : cell->z - prev->z);
        if (distance != 1 || visited[i] || prev->cost >= cell->cost ||
            edge_blocked(mouse, prev->address, cell->address))
            continue;
        if (prev->address == snap->cursor) return cell;
        visited[i] = 1;
        step = first_step(mouse, snap, prev, visited);
        if (step) return step;
    }
    return NULL;
}

/* ---- playback -------------------------------------------------------------------------- */

void mga_mouse_reset(MgaMouse *mouse) {
    memset(mouse, 0, sizeof(*mouse));
}

static void drop_intent(MgaMouse *mouse) {
    mouse->intent = MGA_INTENT_NONE;
    mouse->confirm = 0;
    mouse->tries = 0;
    mouse->idle = 0;
    mouse->blocked_count = 0;
}

static void set_intent(MgaMouse *mouse, MgaMouseIntentKind kind, int target, int confirm) {
    drop_intent(mouse);
    mouse->intent = kind;
    mouse->target = target;
    mouse->confirm = confirm;
    mouse->option = -1;
}

static void press(MgaMouse *mouse, uint32_t button) {
    mouse->press = button;
    mouse->play = MGA_PLAY_HOLD;
    mouse->play_samples = 0;
    mouse->play_since = mouse->pad_reads;
}

/* Advances the press being played by one sample. Returns 1 while it is still going on. */
static int play(MgaMouse *mouse, uint32_t *buttons) {
    *buttons = 0;
    while (mouse->play != MGA_PLAY_IDLE) {
        int seen = mouse->pad_reads - mouse->play_since >= PLAY_READS;
        if (mouse->play_samples < PLAY_SAMPLES || (!seen && mouse->play_samples < PLAY_MAX)) {
            mouse->play_samples++;
            if (mouse->play == MGA_PLAY_HOLD) *buttons = mouse->press;
            return 1;
        }
        mouse->play = mouse->play == MGA_PLAY_HOLD ? MGA_PLAY_GAP : MGA_PLAY_IDLE;
        mouse->play_samples = 0;
        mouse->play_since = mouse->pad_reads;
    }
    return 0;
}

/* Presses a button that should change `value`. Gives up once the game has ignored it
 * MAX_TRIES times in a row; returns 0 then. */
static int press_to_change(MgaMouse *mouse, uint32_t button, uint32_t value) {
    if (mouse->tries && mouse->before == value) {
        if (mouse->tries >= MAX_TRIES) return 0;
    } else {
        mouse->tries = 0;
        mouse->idle = 0;
    }
    mouse->before = value;
    mouse->tries++;
    press(mouse, button);
    return 1;
}

static void confirm_and_finish(MgaMouse *mouse) {
    if (mouse->confirm) press(mouse, PAD_CIRCLE);
    drop_intent(mouse);
}

static void run_card(MgaMouse *mouse, const Snapshot *snap) {
    int count = snap->hand_count, target = mouse->target;
    if (!hand_is_open(snap->state) || target >= count || !snap->usable[target] ||
        snap->hand_index < 0 || snap->hand_index >= count) {
        drop_intent(mouse);
        return;
    }
    if (snap->hand_index != target) {
        /* LEFT and RIGHT wrap around and skip unusable cards: take the shorter way. */
        int right = 0, left = 0;
        for (int i = snap->hand_index; i != target; i = (i + 1) % count)
            right += snap->usable[(i + 1) % count];
        for (int i = snap->hand_index; i != target; i = (i + count - 1) % count)
            left += snap->usable[(i + count - 1) % count];
        if (!press_to_change(
                mouse, right <= left ? PAD_RIGHT : PAD_LEFT, (uint32_t)snap->hand_index))
            drop_intent(mouse);
        return;
    }
    if (mouse->option >= 0 && snap->option_rows > 1 && snap->option != mouse->option) {
        if (!press_to_change(
                mouse, mouse->option ? PAD_DOWN : PAD_UP, 0x100u | (uint32_t)snap->option))
            drop_intent(mouse);
        return;
    }
    confirm_and_finish(mouse);
}

static void run_cell(MgaMouse *mouse, const Snapshot *snap) {
    const Cell *target = find_cell(snap, mouse->cell);
    const Cell *cursor = find_cell(snap, snap->cursor);
    const Cell *step = NULL;
    uint8_t visited[MAX_CELLS] = {0};
    if (snap->state != STATE_MOVE || !target || !cursor) {
        drop_intent(mouse);
        return;
    }
    if (snap->cursor == mouse->cell) {
        confirm_and_finish(mouse);
        return;
    }
    if (mouse->tries >= MAX_TRIES && mouse->before == snap->cursor) {
        /* The edge between the two cells is closed: remember it and look for another way. */
        if (mouse->blocked_count == MGA_MOUSE_MAX_BLOCKED) {
            drop_intent(mouse);
            return;
        }
        mouse->blocked[mouse->blocked_count][0] = mouse->step_from;
        mouse->blocked[mouse->blocked_count++][1] = mouse->step_to;
        mouse->tries = 0;
    }
    if (target->cost != UNREACHABLE && mouse->cell != snap->unit_cell)
        step = first_step(mouse, snap, target, visited);
    if (!step) {
        /* Out of range from here, or back to the start: CROSS clears the path. With no path it
         * would leave the move instead. */
        if (snap->path_length <= 0 ||
            !press_to_change(mouse, PAD_CROSS, 0x80000000u | (uint32_t)snap->path_length))
            drop_intent(mouse);
        return;
    }
    mouse->step_from = cursor->address;
    mouse->step_to = step->address;
    if (!press_to_change(
            mouse, pad_for_delta(snap, step->x - cursor->x, step->z - cursor->z), snap->cursor))
        drop_intent(mouse);
}

static void run_facing(MgaMouse *mouse, const Snapshot *snap) {
    if (snap->state != STATE_FACING || snap->substate != 0) {
        drop_intent(mouse);
    } else if (snap->facing == mouse->target) {
        confirm_and_finish(mouse);
    } else if (!press_to_change(
                   mouse,
                   pad_for_delta(
                       snap, s_facing_dx[mouse->target], s_facing_dz[mouse->target]),
                   (uint32_t)snap->facing)) {
        drop_intent(mouse);
    }
}

static void run_target(MgaMouse *mouse, const Snapshot *snap) {
    int count = snap->target_count, target = mouse->target, up;
    if (target >= count || snap->targets[target].address != mouse->object) {
        drop_intent(mouse);
        return;
    }
    if (snap->target_index == target) {
        confirm_and_finish(mouse);
        return;
    }
    /* LEFT goes up the list and RIGHT down; both wrap around. */
    up = (target - snap->target_index + count) % count;
    if (!press_to_change(
            mouse, up <= count - up ? PAD_LEFT : PAD_RIGHT, (uint32_t)snap->target_index))
        drop_intent(mouse);
}

static void run_row(MgaMouse *mouse, const Snapshot *snap) {
    const RowList *list = &snap->list;
    int down = 0, up = 0;
    if (list->id != mouse->list || !list->id || mouse->target >= list->count ||
        !list->enabled[mouse->target] || list->selected < 0) {
        drop_intent(mouse);
        return;
    }
    if (list->selected == mouse->target) {
        confirm_and_finish(mouse);
        return;
    }
    /* UP and DOWN wrap around and skip disabled rows. */
    for (int i = list->selected; i != mouse->target; i = (i + 1) % list->count)
        down += list->enabled[(i + 1) % list->count];
    for (int i = list->selected; i != mouse->target; i = (i + list->count - 1) % list->count)
        up += list->enabled[(i + list->count - 1) % list->count];
    if (!press_to_change(mouse, down <= up ? PAD_DOWN : PAD_UP, (uint32_t)list->selected))
        drop_intent(mouse);
}

/* ---- pointer events -------------------------------------------------------------------- */

static void hud_position(
    const MgaMouseHost *host, const SrPointerState *pointer, const char *widget,
    const float box[4], float *x, float *y) {
    *x = pointer->u * 480.0f;
    *y = pointer->v * 272.0f;
    if (host->hud_map) host->hud_map(host->context, pointer, widget, box, x, y);
}

#define HAND_WIDGET "lay_card"
static const float s_hand_box[4] = {24.0f, 222.0f, 456.0f, 272.0f};

static int hit_row(
    const MgaMouseHost *host, const Snapshot *snap, const SrPointerState *pointer) {
    const RowList *list = &snap->list;
    float box[4], x, y;
    int row;
    box[0] = list->left;
    box[1] = list->top;
    box[2] = list->left + list->width;
    box[3] = list->top + ROW_HEIGHT * (float)list->count;
    hud_position(host, pointer, list->widget, box, &x, &y);
    if (x < box[0] || x >= box[2] || y < box[1] || y >= box[3]) return -1;
    row = (int)((y - box[1]) / ROW_HEIGHT);
    return row < list->count && list->enabled[row] ? row : -1;
}

static void on_left(
    MgaMouse *mouse, const MgaMouseHost *host, const Snapshot *snap,
    const SrPointerState *pointer) {
    if (!snap->has_menu || snap->blocked) {
        /* Title, dialogue, enemy phase, save screens: the plain OK button. */
        drop_intent(mouse);
        press(mouse, PAD_CIRCLE);
        return;
    }
    /* Ignore clicks while the menu animates, or they would land on whatever opens next. */
    if (!pointer->inside || (!snap->accepts && snap->state != STATE_MOVE)) return;

    if (hand_is_open(snap->state) && snap->picks < 2) {
        float x, y;
        int option, card;
        hud_position(host, pointer, HAND_WIDGET, s_hand_box, &x, &y);
        option = hit_option(snap, x, y);
        card = option < 0 ? hit_card(snap, x, y) : snap->hand_index;
        if (card >= 0 && card < snap->hand_count && snap->usable[card]) {
            set_intent(mouse, MGA_INTENT_CARD, card, option >= 0 || card == snap->hand_index);
            mouse->option = option;
        }
    } else if (snap->state == STATE_MOVE) {
        const Cell *cell = hit_cell(host, snap, pointer->u, pointer->v);
        if (cell) {
            set_intent(mouse, MGA_INTENT_CELL, 0, cell->address == snap->cursor);
            mouse->cell = cell->address;
        }
    } else if (snap->state == STATE_FACING && snap->substate == 0) {
        int facing = pointed_facing(host, snap, pointer->u, pointer->v);
        if (facing >= 0) set_intent(mouse, MGA_INTENT_FACING, facing, 1);
    } else if (snap->target_count) {
        /* Selecting a target pans the camera, so the first click only selects. */
        int target = hit_target(snap, pointer->u, pointer->v);
        if (target >= 0) {
            set_intent(mouse, MGA_INTENT_TARGET, target, target == snap->target_index);
            mouse->object = snap->targets[target].address;
        }
    } else if (snap->state == STATE_THROW && snap->cell_count) {
        /* The other cells of the area are not known here: step towards the pointer. */
        int facing = pointed_facing(host, snap, pointer->u, pointer->v);
        drop_intent(mouse);
        if (hit_cell(host, snap, pointer->u, pointer->v)) press(mouse, PAD_CIRCLE);
        else if (facing >= 0)
            press(mouse, pad_for_delta(snap, s_facing_dx[facing], s_facing_dz[facing]));
    } else if (snap->list.id) {
        int row = hit_row(host, snap, pointer);
        if (row >= 0) {
            set_intent(mouse, MGA_INTENT_ROW, row, 1);
            mouse->list = snap->list.id;
        }
    } else {
        press(mouse, PAD_CIRCLE);
    }
}

static void on_motion(
    MgaMouse *mouse, const MgaMouseHost *host, const Snapshot *snap,
    const SrPointerState *pointer) {
    /* A click in progress wins over hovering. */
    if (!pointer->inside || !snap->accepts || mouse->confirm ||
        mouse->intent == MGA_INTENT_CELL)
        return;
    if (hand_is_open(snap->state) && snap->picks < 2) {
        float x, y;
        int card;
        hud_position(host, pointer, HAND_WIDGET, s_hand_box, &x, &y);
        card = hit_option(snap, x, y) < 0 ? hit_card(snap, x, y) : -1;
        if (card >= 0 && snap->usable[card] && card != snap->hand_index &&
            !(mouse->intent == MGA_INTENT_CARD && mouse->target == card))
            set_intent(mouse, MGA_INTENT_CARD, card, 0);
    } else if (snap->state == STATE_FACING && snap->substate == 0) {
        int facing = pointed_facing(host, snap, pointer->u, pointer->v);
        if (facing >= 0 && facing != snap->facing &&
            !(mouse->intent == MGA_INTENT_FACING && mouse->target == facing))
            set_intent(mouse, MGA_INTENT_FACING, facing, 0);
    } else if (snap->list.id) {
        int row = hit_row(host, snap, pointer);
        if (row >= 0 && row != snap->list.selected &&
            !(mouse->intent == MGA_INTENT_ROW && mouse->target == row)) {
            set_intent(mouse, MGA_INTENT_ROW, row, 0);
            mouse->list = snap->list.id;
        }
    }
}

static uint32_t wheel_button(const Snapshot *snap, int up) {
    if (snap->has_menu && !snap->blocked) {
        if (hand_is_open(snap->state) || snap->state == STATE_EQUIP ||
            snap->state == STATE_ATTACK || snap->state == STATE_EFFECT)
            return up ? PAD_LEFT : PAD_RIGHT;
        if (snap->state == STATE_MOVE) return up ? PAD_L : PAD_R;   /* turn the camera */
    }
    return up ? PAD_UP : PAD_DOWN;
}

uint32_t mga_mouse_sample(
    MgaMouse *mouse, const MgaMouseHost *host,
    const SrPointerState *pointer, uint32_t buttons) {
    Snapshot snap;
    uint32_t played;

    mouse->pad_reads = pointer->pad_reads;
    if (buttons) {
        /* The player is using the pad or keyboard: get out of the way. */
        drop_intent(mouse);
        mouse->wheel = 0;
        mouse->play = MGA_PLAY_IDLE;
        return buttons;
    }
    if (pointer->wheel) {
        drop_intent(mouse);
        mouse->wheel += pointer->wheel;
        if (mouse->wheel > MAX_WHEEL) mouse->wheel = MAX_WHEEL;
        if (mouse->wheel < -MAX_WHEEL) mouse->wheel = -MAX_WHEEL;
    }
    if (!pointer->presses && !pointer->moved && !mouse->wheel && !mouse->intent) {
        play(mouse, &played);
        return played;
    }

    take_snapshot(host, &snap);
    if (pointer->presses & SR_POINTER_RIGHT) {
        drop_intent(mouse);
        mouse->wheel = 0;
        press(mouse, PAD_CROSS);
    } else if (pointer->presses & SR_POINTER_LEFT) {
        mouse->wheel = 0;
        on_left(mouse, host, &snap, pointer);
    } else if (pointer->moved) {
        on_motion(mouse, host, &snap, pointer);
    }

    if (play(mouse, &played)) return played;
    if (mouse->wheel) {
        int up = mouse->wheel > 0;
        press(mouse, wheel_button(&snap, up));
        mouse->wheel += up ? -1 : 1;
    } else if (mouse->intent) {
        if (!snap.has_menu || snap.blocked || ++mouse->idle > MAX_IDLE) {
            drop_intent(mouse);
        } else if (snap.accepts) {
            switch (mouse->intent) {
            case MGA_INTENT_CARD: run_card(mouse, &snap); break;
            case MGA_INTENT_CELL: run_cell(mouse, &snap); break;
            case MGA_INTENT_FACING: run_facing(mouse, &snap); break;
            case MGA_INTENT_ROW: run_row(mouse, &snap); break;
            case MGA_INTENT_TARGET: run_target(mouse, &snap); break;
            case MGA_INTENT_NONE: break;
            }
        }
    }
    play(mouse, &played);
    return played;
}
