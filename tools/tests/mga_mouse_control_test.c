/* Mouse control against a small model of the game's card menu in fake guest memory. The model
 * follows docs/re/ui_cursor_state.md; it holds no game data. */
#include "mouse_control.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum {
    BASE = 0x09000000, CTX = BASE, MENU = BASE + 0x1000, UNIT = BASE + 0x2000,
    WIDGET = BASE + 0x3000, HAND = BASE + 0x3800, MARKER = BASE + 0x3900,
    LIST = BASE + 0x4000, COMMAND = BASE + 0x4800, SUBMENU = BASE + 0x4900, CELLS = BASE + 0x5000, ENTRIES = BASE + 0x6000,
    TARGETS = BASE + 0x7000, OWNERS = BASE + 0x8000, ENEMY = BASE + 0xb000,
    ENEMY_MENU = BASE + 0xc000, ARENA = 0xd000,
};
enum { W = 5, H = 4, RANGE = 4 };
enum { UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80, CIRCLE = 0x2000, CROSS = 0x4000 };

static int failures;
static uint8_t arena[ARENA];
static uint8_t statics[0x400];      /* 0x089e17b0: camera */
static uint8_t stance_rows[0x1c * 7];
static uint32_t ctx_ptr, mode[2], modal[2];

static int closed_a, closed_b;      /* one closed edge between two cells, -1 = none */
static uint32_t last_buttons, last_edge;
static int confirms, cancels, presses;

static void check(const char *name, int ok) {
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", name);
        failures++;
    }
}

int sr_input_pointer_enabled(void) { return 1; }

static uint8_t *at(uint32_t address, uint32_t size) {
    if (address >= BASE && address + size <= BASE + ARENA) return arena + (address - BASE);
    if (address >= 0x089e17b0u && address + size <= 0x089e17b0u + sizeof(statics))
        return statics + (address - 0x089e17b0u);
    if (address >= 0x08943728u && address + size <= 0x08943728u + sizeof(stance_rows))
        return stance_rows + (address - 0x08943728u);
    if (address == 0x089a91b8u) return (uint8_t *)&ctx_ptr;
    if (address == 0x089c939cu || address == 0x089c93a0u)
        return (uint8_t *)&mode[(address - 0x089c939cu) / 4];
    if (address == 0x089c0df8u || address == 0x089c0dfcu)
        return (uint8_t *)&modal[(address - 0x089c0df8u) / 4];
    return NULL;
}

static int fake_read(void *context, uint32_t address, void *out, uint32_t size) {
    uint8_t *p = at(address, size);
    (void)context;
    if (!p) return 0;
    memcpy(out, p, size);
    return 1;
}

static void w8(uint32_t a, int v) { *at(a, 1) = (uint8_t)v; }
static void w16(uint32_t a, int v) { uint16_t x = (uint16_t)v; memcpy(at(a, 2), &x, 2); }
static void w32(uint32_t a, uint32_t v) { memcpy(at(a, 4), &v, 4); }
static void wf(uint32_t a, float v) { memcpy(at(a, 4), &v, 4); }
static int r8(uint32_t a) { return (int8_t)*at(a, 1); }
static int r16(uint32_t a) { int16_t x; memcpy(&x, at(a, 2), 2); return x; }
static uint32_t r32(uint32_t a) { uint32_t x; memcpy(&x, at(a, 4), 4); return x; }

static uint32_t cell_address(int i) { return CELLS + 12u * (uint32_t)i; }
static int cursor(void) { return (int)((r32(MENU + 0x1c8) - CELLS) / 12u); }

static int edge_open(int a, int b) {
    int dx = a % W - b % W, dz = a / W - b / W;
    if (dx * dx + dz * dz != 1) return 0;
    return !((a == closed_a && b == closed_b) || (a == closed_b && b == closed_a));
}

/* The game recomputes every cell's distance from the cursor after each step. */
static void flood(int from, int range) {
    int cost[W * H];
    for (int i = 0; i < W * H; i++) cost[i] = i == from ? 0 : 0xffff;
    for (int pass = 0; pass < range; pass++)
        for (int a = 0; a < W * H; a++)
            for (int b = 0; b < W * H; b++)
                if (cost[a] == pass && edge_open(a, b) && cost[b] > pass + 1) cost[b] = pass + 1;
    for (int i = 0; i < W * H; i++) w16(ENTRIES + 12u * (uint32_t)i + 10u, cost[i]);
}

static void start_move(int unit_cell) {
    w16(MENU + 0x124, 6);
    w32(MENU + 0x1bc, LIST);
    w8(MENU + 0x1c5, W * H);
    w8(MENU + 0x1c4, RANGE);
    w8(MENU + 0x1c6, 0);
    w32(MENU + 0x1c8, cell_address(unit_cell));
    w32(UNIT + 0xa3c, cell_address(unit_cell));
    for (int i = 0; i < W * H; i++) {
        w32(LIST + 4u * (uint32_t)i, cell_address(i));
        w32(LIST + 4u * (uint32_t)(W * H + i), ENTRIES + 12u * (uint32_t)i);
        w8(cell_address(i), i % W);
        w8(cell_address(i) + 2, i / W);
    }
    flood(unit_cell, RANGE);
}

static void setup(void) {
    memset(arena, 0, sizeof(arena));
    memset(statics, 0, sizeof(statics));
    ctx_ptr = CTX;
    mode[0] = mode[1] = modal[0] = modal[1] = 0;
    closed_a = closed_b = -1;
    last_buttons = last_edge = 0;
    confirms = cancels = presses = 0;
    w32(CTX + 0x40, MENU);
    w32(MENU + 0x50, UNIT);
    w32(UNIT + 0x828, 0x40000000u);
    w32(UNIT + 0x9c, HAND);
    w16(UNIT + 0x98, 6);
    w32(UNIT + 0xc60, MARKER);
    w32(MENU + 0x490, WIDGET);
    w32(MENU + 0x4a8, 1);
    w32(WIDGET + 0x1c0, 3);
    w16(WIDGET + 0x1d0, 2);
    w16(MENU + 0x124, 2);
    for (int i = 0; i < 6; i++) {
        w16(HAND + 4u * (uint32_t)i, 100 + i);
        w16(HAND + 4u * (uint32_t)i + 2u, 1);
    }
    /* Orthographic-like camera looking down: x to the right, z down the screen, w = 2. */
    wf(0x089e17b0u + 0xc0u, 2.0f / 5000.0f);
    wf(0x089e17b0u + 0xc0u + 36u, -2.0f / 4000.0f);
    wf(0x089e17b0u + 0xc0u + 48u, -2.0f);
    wf(0x089e17b0u + 0xc0u + 52u, 2.0f);
    wf(0x089e17b0u + 0xc0u + 60u, 2.0f);
}

/* A command list: item i has flags[i]; the last item owns the submenu if there is one. */
static void make_list(uint32_t object, const uint32_t *flags, int count, uint32_t submenu) {
    w16(object, count);
    w32(object + 12, object + 0x20);
    for (int i = 0; i < count; i++) w32(object + 0x24 + 0x10 * (uint32_t)i, flags[i]);
    if (submenu) w32(object + 0x2c + 0x10 * (uint32_t)(count - 1), submenu);
}

static void move_in_list(uint32_t object, int step) {
    int count = r16(object), i = r16(object + 8);
    do i = (i + step + count) % count; while ((r32(object + 0x24 + 0x10 * (uint32_t)i) & 6) != 4);
    w16(object + 8, i);
}

/* One game frame: edge-triggered buttons, as mga_ui_state_*_update do. */
static void game_frame(uint32_t buttons) {
    uint32_t edge = buttons & ~last_buttons;
    int state = r16(MENU + 0x124);
    last_buttons = buttons;
    if (!edge) return;
    last_edge = edge;
    presses++;
    if (mode[0] || modal[0]) {
        confirms += edge == CIRCLE;
        return;
    }
    if (edge == CIRCLE) { confirms++; return; }
    if (state == 10 || state == 16) {
        int n = r8(MENU + 0x450), i = r8(MENU + 0x451);
        if (edge & (UP | LEFT)) w8(MENU + 0x451, (i + 1) % n);
        if (edge & (DOWN | RIGHT)) w8(MENU + 0x451, (i + n - 1) % n);
    } else if (state == 2 || state == 12) {
        int n = r16(UNIT + 0x98), i = r8(MENU + 0x1a4);
        int step = edge == RIGHT ? 1 : edge == LEFT ? n - 1 : 0;
        if (edge == UP) w8(MENU + 0x1a5, 0);
        if (edge == DOWN) w8(MENU + 0x1a5, 1);
        if (step) {
            do i = (i + step) % n; while (r16(HAND + 4u * (uint32_t)i + 2u) != 1);
            w8(MENU + 0x1a4, i);
        }
    } else if (state == 6) {
        int lr = (edge == LEFT) - (edge == RIGHT), ud = (edge == UP) - (edge == DOWN);
        int at_cell = cursor(), length = r8(MENU + 0x1c6);
        /* yaw 0x4000..0x7fff: dx = ud, dz = -lr */
        int x = at_cell % W + ud, z = at_cell / W - lr, next = z * W + x;
        if (edge == CROSS) {
            int home = (int)((r32(UNIT + 0xa3c) - CELLS) / 12u);
            if (length) { w8(MENU + 0x1c6, 0); w32(MENU + 0x1c8, cell_address(home)); flood(home, RANGE); }
            else cancels++;
        } else if (lr || ud) {
            if (x < 0 || x >= W || z < 0 || z >= H || length >= RANGE || !edge_open(at_cell, next)) return;
            w32(MENU + 0x1c8, cell_address(next));
            w8(MENU + 0x1c6, length + 1);
            flood(next, RANGE - length - 1);
        }
    } else if (state == 8) {
        uint32_t object = r16(COMMAND + 2) & 1 ? SUBMENU : COMMAND;
        if (edge == UP || edge == DOWN) move_in_list(object, edge == UP ? -1 : 1);
    } else if (state == 7 && r16(MENU + 0x454) == 1) {
        int row = (int)r32(MENU + 0x4b0) + (edge == DOWN) - (edge == UP);
        w32(MENU + 0x4b0, (uint32_t)((row + 3) % 3));
    } else if (state == 7) {
        int lr = (edge == LEFT) - (edge == RIGHT), ud = (edge == UP) - (edge == DOWN);
        int dx = ud, dz = -lr;
        if (dx || dz) w8(MENU + 0x1ce, dz > 0 ? 0 : dx > 0 ? 1 : dz < 0 ? 2 : 3);
    }
}

static MgaMouse mouse;
static char mapped[24];   /* the HUD widget the mouse was last compared with */
static void fake_hud_map(
    void *context, const SrPointerState *pointer, const char *widget, const float box[4],
    float *x, float *y) {
    (void)context, (void)pointer, (void)box, (void)x, (void)y;
    snprintf(mapped, sizeof(mapped), "%s", widget);
}
static const MgaMouseHost host = {fake_read, fake_hud_map, NULL};

static int vblanks_per_frame = 2;       /* 30 fps game, 60 Hz sampling */

static void run(const SrPointerState *first, int samples) {
    static uint32_t reads, oldest;
    static int clock;
    SrPointerState idle = first ? *first : (SrPointerState){0};
    idle.moved = 0;
    idle.presses = 0;
    idle.wheel = 0;
    for (int i = 0; i < samples; i++) {
        SrPointerState now = i == 0 && first ? *first : idle;
        uint32_t buttons;
        now.pad_reads = reads;
        buttons = mga_mouse_sample(&mouse, &host, &now, 0);
        /* The game sees only the oldest sample since its last read. */
        if (clock++ % vblanks_per_frame == 0) oldest = buttons;
        if (clock % vblanks_per_frame == 0) {
            game_frame(oldest);
            reads++;
        }
    }
}

static SrPointerState pointer_at(float x, float y, uint32_t button) {
    SrPointerState p = {0};
    p.inside = 1;
    p.u = x / 480.0f;
    p.v = y / 272.0f;
    p.moved = 1;
    p.presses = button;
    return p;
}

static void click(float x, float y, int samples) {
    SrPointerState p = pointer_at(x, y, SR_POINTER_LEFT);
    run(&p, samples);
}

/* Screen centre of a cell under the test camera: 96 x 68 px per cell. */
static void click_cell(int i, int samples) {
    click(((float)(i % W) + 0.5f) * 96.0f, ((float)(i / W) + 0.5f) * 68.0f, samples);
}

static void hover(float x, float y, int samples) {
    SrPointerState p = pointer_at(x, y, 0);
    run(&p, samples);
}

static void test_hand(void) {
    SrPointerState p;
    setup(); mga_mouse_reset(&mouse);
    p = pointer_at(24.5f + 73.6f * 2 + 30, 250, 0);
    run(&p, 60);
    check("hover selects a card", r8(MENU + 0x1a4) == 2 && confirms == 0 && presses == 2);
    click(24.5f + 73.6f * 5 + 30, 250, 60);
    check("click on another card selects it", r8(MENU + 0x1a4) == 5 && confirms == 0);
    check("the walk takes the shorter way round", presses == 2 + 3);
    p = pointer_at(24.5f + 30, 250, 0);
    run(&p, 60);
    check("wraps past the end", r8(MENU + 0x1a4) == 0 && last_edge == RIGHT);
    click(24.5f + 67 + 20, 226, 60);
    check("click on MOVE picks it and confirms", r8(MENU + 0x1a5) == 1 && confirms == 1);
    click(24.5f + 30, 210, 60);
    check("click on the raised card confirms", confirms == 2 && r8(MENU + 0x1a4) == 0);
    click(300, 100, 60);
    check("click on nothing does nothing", confirms == 2);

    w16(HAND + 4u * 3u + 2u, 0);
    presses = 0;
    click(24.5f + 73.6f * 3 + 30, 250, 60);
    check("unusable card is ignored", presses == 0 && r8(MENU + 0x1a4) == 0);
    click(24.5f + 73.6f * 4 + 30, 250, 60);
    check("walk skips an unusable card", r8(MENU + 0x1a4) == 4 && presses == 2);

    p = (SrPointerState){0};
    p.wheel = -1;
    run(&p, 30);
    check("wheel moves one card", r8(MENU + 0x1a4) == 5);
}

static void test_gates(void) {
    SrPointerState p;
    setup(); mga_mouse_reset(&mouse);
    w32(WIDGET + 0x1c0, 1);
    click(24.5f + 30, 210, 60);
    check("click while the hand animates is ignored", presses == 0);
    w32(WIDGET + 0x1c0, 3);
    mode[0] = 0x08000000u;
    click(24.5f + 73.6f * 3, 250, 30);
    check("click during a dialogue is OK", confirms == 1 && r8(MENU + 0x1a4) == 0);
    mode[0] = 0;
    ctx_ptr = 0;
    click(10, 10, 30);
    check("click without a menu is OK", last_edge == CIRCLE);
    ctx_ptr = 0x00001234u;
    click(10, 10, 30);
    check("bad pointers are survived", last_edge == CIRCLE);
    ctx_ptr = CTX;

    p = pointer_at(24.5f + 73.6f * 3 + 30, 250, 0);
    presses = 0;
    check("pad input passes through", mga_mouse_sample(&mouse, &host, &p, 0x1000u) == 0x1000u);
    run(NULL, 60);
    check("pad input cancels the pointer", presses == 0 && r8(MENU + 0x1a4) == 0);
}

static void test_move(void) {
    SrPointerState p;
    setup(); mga_mouse_reset(&mouse);
    w16(CTX + 0x90, 0x6000);
    start_move(0);
    click_cell(2 * W + 1, 120);
    check("cursor reaches the cell", cursor() == 2 * W + 1 && r8(MENU + 0x1c6) == 3);
    check("first click does not confirm", confirms == 0 && cancels == 0);
    click_cell(2 * W + 1, 60);
    check("second click confirms", confirms == 1);
    click_cell(4, 200);
    check("out of reach from here: restart and go direct",
          cursor() == 4 && r8(MENU + 0x1c6) == 4 && cancels == 0);
    click_cell(0, 60);
    check("clicking the start clears the path", cursor() == 0 && r8(MENU + 0x1c6) == 0);
    presses = 0;
    click_cell(3 * W + 4, 200);
    check("a cell out of range is refused", cursor() == 0 && presses == 0 && cancels == 0);
    p = pointer_at(10, 10, SR_POINTER_RIGHT);
    run(&p, 30);
    check("right click cancels", cancels == 1);

    setup(); mga_mouse_reset(&mouse);
    w16(CTX + 0x90, 0x6000);
    closed_a = 0; closed_b = 1;
    start_move(0);
    click_cell(1, 400);
    check("walks around a closed edge", cursor() == 1 && r8(MENU + 0x1c6) == 3);

    setup(); mga_mouse_reset(&mouse);
    start_move(0);
    w32(MARKER + 0x138, 1);
    click_cell(1, 30);
    check("waits for the marker to stop", presses == 0);
    w32(MARKER + 0x138, 0);
    w16(CTX + 0x90, 0x6000);
    run(NULL, 60);
    check("then moves", cursor() == 1);
}

static void test_facing(void) {
    setup(); mga_mouse_reset(&mouse);
    w16(CTX + 0x90, 0x6000);
    start_move(W + 1);
    w16(MENU + 0x124, 7);
    hover(1.5f * 96.0f, 20.0f, 60);
    check("hover turns the unit", *at(MENU + 0x1ce, 1) == 2 && confirms == 0);
    click(4.0f * 96.0f, 1.5f * 68.0f, 60);
    check("click faces that way and confirms", *at(MENU + 0x1ce, 1) == 1 && confirms == 1);
}

static void test_command_list(void) {
    static const uint32_t items[5] = {4, 0, 2, 0, 5}, sub[2] = {4, 4};
    setup(); mga_mouse_reset(&mouse);
    w16(MENU + 0x124, 8);
    w32(MENU + 0x1a0, COMMAND);
    w32(MENU + 0x4a8, 0);
    make_list(COMMAND, items, 5, SUBMENU);
    make_list(SUBMENU, sub, 2, 0);
    hover(75, 61 + 18 * 3 + 9, 60);
    check("hover selects past a hidden item", r16(COMMAND + 8) == 4 && confirms == 0 && presses == 1);
    click(75, 61 + 18 + 9, 60);
    check("a disabled row is ignored", r16(COMMAND + 8) == 4 && confirms == 0 && presses == 1);
    click(300, 61 + 9, 60);
    check("a click beside the list is ignored", confirms == 0 && presses == 1);
    click(75, 61 + 9, 60);
    check("click picks the row and confirms it", r16(COMMAND + 8) == 0 && confirms == 1);

    w16(COMMAND + 8, 4);
    w16(COMMAND + 2, 1);
    presses = 0;
    click(75, 61 + 9, 60);
    check("the parent list is closed to clicks", presses == 0);
    click(220, 115 + 18 + 9, 60);
    check("click in the submenu", r16(SUBMENU + 8) == 1 && confirms == 2);
    check("the submenu moves with its list", strcmp(mapped, "lay_sysmenu") == 0);
    w16(SUBMENU + 2, 2);
    click(220, 115 + 9, 60);
    check("busy submenu is ignored", r16(SUBMENU + 8) == 1 && confirms == 2);

    /* Against a wall the hidden item is a fifth row, which moves the submenu down. */
    w16(COMMAND + 2, 0);
    w32(COMMAND + 0x24 + 0x20, 4);
    click(75, 61 + 18 * 2 + 9, 60);
    check("the fifth row takes its place", confirms == 3 && r16(COMMAND + 8) == 2);
    w16(COMMAND + 8, 4);
    w16(COMMAND + 2, 1);
    w16(SUBMENU + 2, 0);
    click(220, 61 + 18 * 4 + 9, 60);
    check("submenu beside the fifth row", r16(SUBMENU + 8) == 0 && confirms == 4);
}

static void test_stance_list(void) {
    static const int rows[7] = {0, -1, 1, 2, -1, -1, -1};
    float x = 1.5f * 96.0f + 24.0f, y = 1.5f * 68.0f - 10.6f;
    setup(); mga_mouse_reset(&mouse);
    start_move(W + 1);
    w16(MENU + 0x124, 7);
    w16(MENU + 0x454, 1);
    for (uint32_t i = 0; i < 7; i++) {
        w32(0x08943728u + 0x1c * i, (uint32_t)rows[i]);
        w32(0x08943728u + 0x1c * i + 4, i == 6 ? 0xffffffffu : 1u << i);
    }
    hover(x + 30, y + 18 + 9, 60);
    check("hover selects a stance", r32(MENU + 0x4b0) == 1 && confirms == 0);
    check("the stance list is its own widget", strcmp(mapped, "lay_posture") == 0);
    click(x - 40, y + 9, 60);
    check("click beside the stances is ignored", r32(MENU + 0x4b0) == 1 && confirms == 0);
    click(x + 30, y + 36 + 9, 60);
    check("click picks the stance and confirms", r32(MENU + 0x4b0) == 2 && confirms == 1);
    w16(MENU + 0x454, 2);
    click(x + 30, y + 9, 60);
    check("clicks while the unit walks are ignored", confirms == 1);
}

/* Candidate i stands on a cell: even ones are units, odd ones map objects. */
static void put_target(int i, int cell) {
    uint32_t object = TARGETS + 0x80u * (uint32_t)i, base = object + 0x10;
    w32(MENU + 0x1f0 + 0x28u * (uint32_t)i, object);
    w8(object + 4, i & 1);
    if (!(i & 1)) {
        uint32_t owner = OWNERS + 0xb00u * (uint32_t)(i / 2);
        w32(object + 8, owner);
        base = owner + 0xa10;
    }
    wf(base, ((float)(cell % W) + 0.5f) * 2000.0f);
    wf(base + 8, ((float)(cell / W) + 0.5f) * 2000.0f);
    wf(object + 0x24, 1000.0f);
}

static void test_attack(void) {
    SrPointerState p;
    setup(); mga_mouse_reset(&mouse);
    w16(MENU + 0x124, 10);
    w32(UNIT + 0x828, 0xc0000000u);     /* as seen while the unit aims */
    put_target(0, 4);
    put_target(1, 2 * W + 1);
    put_target(2, 3 * W + 3);
    put_target(3, W);
    w8(MENU + 0x450, 4);
    w8(MENU + 0x451, 3);
    hover(1.5f * 96.0f, 2.5f * 68.0f, 60);
    check("hover leaves the target alone", presses == 0);
    click_cell(4, 60);
    check("click selects a unit, wrapping", r8(MENU + 0x451) == 0 && last_edge == LEFT &&
          presses == 1 && confirms == 0);
    click_cell(3 * W + 3, 60);
    check("click selects over several steps", r8(MENU + 0x451) == 2 && confirms == 0);
    click_cell(2 * W + 1, 60);
    check("click selects a map object", r8(MENU + 0x451) == 1 && last_edge == RIGHT);
    click_cell(2 * W + 3, 60);
    check("click on empty ground is ignored", r8(MENU + 0x451) == 1 && confirms == 0);
    click_cell(2 * W + 1, 60);
    check("click on the selected target attacks", confirms == 1);
    w16(MENU + 0x454, 1);
    click_cell(2 * W + 1, 60);
    check("clicks after that are ignored", confirms == 1);
    w16(MENU + 0x454, 0);
    w16(MENU + 0x124, 16);
    click_cell(4, 60);
    check("cards with a target work the same", r8(MENU + 0x451) == 0 && confirms == 1);
    p = (SrPointerState){0};
    p.wheel = 1;
    run(&p, 30);
    check("wheel steps the target", r8(MENU + 0x451) == 1);
    w8(MENU + 0x450, 0);
    w8(MENU + 0x451, 0);
    presses = 0;
    click_cell(4, 60);
    check("no target: plain OK", presses == 1 && confirms == 2);
}

static void test_throw(void) {
    setup(); mga_mouse_reset(&mouse);
    w16(CTX + 0x90, 0x6000);
    start_move(W + 1);
    w16(MENU + 0x124, 14);
    w16(MENU + 0x454, 2);
    w32(MENU + 0x4a8, cell_address(W + 1));
    click_cell(W + 3, 30);
    check("click beside the cell steps towards it", last_edge == UP && presses == 1);
    click_cell(W + 1, 30);
    check("click on the cell throws", confirms == 1);
}

static void test_pick_cards(void) {
    setup(); mga_mouse_reset(&mouse);
    w16(MENU + 0x124, 12);
    click(24.5f + 73.6f * 2 + 30, 250, 60);
    check("click selects a card to discard", r8(MENU + 0x1a4) == 2 && confirms == 0);
    click(24.5f + 73.6f * 2 + 30, 250, 60);
    check("click again picks it", confirms == 1);
    click(24.5f + 73.6f * 2 + 67 + 20, 226, 60);
    check("there are no options here", confirms == 1);
    w8(MENU + 0x452, 2);
    click(300, 100, 60);
    check("with both picked any click is OK", confirms == 2);
}

/* The menu of an acting enemy is not the player's. */
static void test_enemy_turn(void) {
    setup(); mga_mouse_reset(&mouse);
    w32(CTX + 0x40, ENEMY_MENU);
    w32(ENEMY_MENU + 0x4c, MENU);
    w32(ENEMY_MENU + 0x50, ENEMY);
    w32(ENEMY + 0x828, 0x40000000u);
    w8(ENEMY + 0x5c, 1);
    click(24.5f + 73.6f * 3 + 30, 250, 60);
    check("skips the menu of an acting enemy", r8(MENU + 0x1a4) == 3 && confirms == 0);
}

static uint32_t seen_presses, seen_calls;
static float seen_u;
static int seen_wheel;
static uint32_t record(const SrPointerState *state, uint32_t buttons) {
    seen_calls++;
    seen_presses |= state->presses;
    seen_u = state->u;
    seen_wheel += state->wheel;
    return buttons | 1u;
}

static void test_script(void) {
    char error[128];
    const char *head = "# psp-recomp mouse script v1\n";
    char text[512];
    static const char *const bad[] = {
        "10 move 480 0\n", "10 move 1\n", "10 jump\n", "10 wheel 0\n", "10 left 3\n",
        "20 left\n10 left\n", "-1 left\n", "x left\n", "10 move nan 3\n",
    };
    sr_pointer_reset_for_test();
    sr_pointer_set_handler(record);
    check("sampling without events is a no-op",
          sr_pointer_sample(0, 0x40u) == 0x40u && seen_calls == 0);
    snprintf(text, sizeof(text), "%s\n10 move 240 136\r\n10 left\n30 wheel -2\n", head);
    check("script parses", sr_pointer_script_parse(text, error, sizeof(error)));
    check("nothing before the first event", sr_pointer_sample(9, 0) == 0 && seen_calls == 0);
    check("handler result is used", sr_pointer_sample(12, 0x40u) == 0x41u);
    check("event content", seen_presses == SR_POINTER_LEFT && fabsf(seen_u - 0.5f) < 1e-6f);
    seen_presses = 0;
    sr_pointer_sample(13, 0);
    check("edges last one sample", seen_presses == 0);
    sr_pointer_sample(30, 0);
    check("wheel", seen_wheel == -2 && sr_pointer_used());
    sr_pointer_set_enabled(0);
    check("disabled", sr_pointer_sample(31, 0x40u) == 0x40u && !sr_pointer_active());
    check("header is required", !sr_pointer_script_parse("10 left\n", error, sizeof(error)));
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        snprintf(text, sizeof(text), "%s%s", head, bad[i]);
        check(bad[i], !sr_pointer_script_parse(text, error, sizeof(error)));
    }
}

/* Every press must reach the game at any frame rate. */
static void test_slow_game(void) {
    for (int rate = 1; rate <= 12; rate++) {
        vblanks_per_frame = rate;
        setup(); mga_mouse_reset(&mouse);
        for (int i = 0; i < 7; i++) {
            click(300, 100, 3 + i);          /* on nothing: shifts the phase */
            mode[0] = 0x08000000u;           /* a dialogue: plain OK */
            click(300, 100, 120);
            mode[0] = 0;
        }
        check("no click is lost", confirms == 7);
        click(24.5f + 73.6f * 3 + 30, 250, 60 * rate);
        check("no step is lost", r8(MENU + 0x1a4) == 3 && presses == 7 + 3);
    }
    vblanks_per_frame = 2;
}

int main(void) {
    test_slow_game();
    test_hand();
    test_gates();
    test_move();
    test_facing();
    test_command_list();
    test_stance_list();
    test_attack();
    test_throw();
    test_pick_cards();
    test_enemy_turn();
    test_script();
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    puts("mouse control: ok");
    return 0;
}
