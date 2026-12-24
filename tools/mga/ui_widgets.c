#include "recomp.h"
#include "ui_layout.h"

#include <stdio.h>
#include <string.h>

/* Tells the UI layer which 2D widget each part of the display list belongs to (P1.3-T11).
 * Object layouts and evidence: docs/re/ui_layout.md in the acid-remix repo. */

#define GU_CONTEXT_PTR 0x089c125cu /* -> {list start, list write pointer, ...} */

#define NODE_PRIORITY 0x14u
#define NODE_COMMANDS 0x2cu
#define WIDGET_LAYOUT 0x08u
#define WIDGET_NODE 0x78u
#define WIDGET_COMMANDS 0x7cu
#define PANEL_WIDGET 0x40u
#define PANEL_LIFE_BAR 0xa8u

#define WIDGET_ELEMENT_COUNT 0x3cu
#define WIDGET_ELEMENTS 0x48u /* -> pointers; the first element is number 1 */
#define ELEMENT_NAME 0x0cu
#define ELEMENT_POSITION 0x3cu /* s16 x, y, in 1/16 pixel */
#define ENEMY_SIGN_ROOT 0x2a4634u /* the element of lay_enehelp that sits on the enemy */

/* A callout: up to CALLOUT_LINES texts, each with a backing and a strip of glyphs. */
#define CALLOUT_LINE_COUNT 0x40u
#define CALLOUT_LINE_FIRST 0x60u
#define CALLOUT_LINE_STRIDE 0x48u
#define TEXT_GLYPHS 0x40u
#define TEXT_BACKING_NODE 0x48u
#define GLYPHS_BUFFER 0x40u
#define BUFFER_NODE 0x90u /* the node itself, not a pointer to it */

/* FNV-1a 64 of the 56-byte header of each .la2 layout, which the game keeps unchanged in RAM. */
enum { LAYOUT_HEADER_SIZE = 0x38 };
static const struct {
    uint64_t header;
    const char *name;
} s_layouts[] = {
    {0x833e0388c42d652bu, "00cost0"},
    {0x101b1e8fbeeea378u, "00life0"},
    {0xf88b1e020a0b2999u, "compass_bg"},
    {0x2048037fb434712eu, "lay_card"},
    {0x7a15c02e4b78e340u, "lay_cddtl"},
    {0xd13c9ef7fc04d7f6u, "lay_cdeffbg"},
    {0x1eafb2f4e29adbd6u, "lay_cdeffect"},
    {0xcdfd8c873a1ea0e9u, "lay_cdget"},
    {0xef22125ef6f36541u, "lay_cdshop"},
    {0xa183afad53e40de4u, "lay_centerbtn"},
    {0xc2eb6bcb8f8c1dddu, "lay_codec"},
    {0xa24556aaa6a0fed1u, "lay_deckedit"},
    {0x4eb22d11b66a4241u, "lay_demotalk"},
    {0xab2e776f1beeed9bu, "lay_enehelp"},
    {0x16ffe689cf1c7136u, "lay_eq"},
    {0x4b9f57248bf6be5du, "lay_friendlife"},
    {0xc247feb6b028f4fau, "lay_gameover"},
    {0x7aabf1034338b24au, "lay_int"},
    {0x20774ab874ac0d70u, "lay_map"},
    {0x7fdd5e0c1d07f595u, "lay_msgwin"},
    {0x32caae9870ed2993u, "lay_option"},
    {0xe827751f5546d1d3u, "lay_posture"},
    {0xced3a7ea9254a345u, "lay_quickinfo"},
    {0x7ba4cec2ed1ecd29u, "lay_rest"},
    {0xf47965ef6b152403u, "lay_result"},
    {0x2820fa9c11baf09eu, "lay_sysmenu"},
    {0x5aec6d2784fe848cu, "lay_title"},
    {0x7b76909790ab4920u, "lay_unitinfo"},
    {0xda37b898e331b133u, "lay_unitlife"},
    {0x819bf9eba3765ef3u, "lay_vsresult"},
    {0x553b3bf2080e9941u, "life_alt"},
    {0x2570999553b5968bu, "maru_eff"},
    {0xb5bef8383468b4f3u, "mission_comp"},
    {0x221c3c14a408c982u, "mission_st_chg"},
};

typedef struct Widget {
    uint32_t address;
    int has_anchor;
    float x, y;
} Widget;

enum { MAX_WIDGETS = 256 };
static Widget s_widgets[MAX_WIDGETS];
static int s_widget_count;

/* Text that hangs on a world point (damage and the like). It shares one 2D node per font with all
 * the text that does not, so its place in that node is noted when the game prints it. */
typedef struct Popup {
    float box[4];
    float x, y; /* the world point */
} Popup;

enum { MAX_POPUPS = 32, FONT_ADVANCE = 9, FONT_WIDTH = 12, FONT_HEIGHT = 20, MAX_TEXT = 64 };
typedef struct Font {
    uint32_t priority; /* of its node */
    int count;
    Popup popups[MAX_POPUPS];
} Font;
static Font s_font_a = {.priority = 0x7fffu}, s_font_b = {.priority = 0x6cu};
static float s_popup_x, s_popup_y;

/* The nodes of the notices that follow a unit. The notices at the screen edge use the same kind of
 * node with the same priorities. */
typedef struct Callout {
    uint32_t node;
    float x, y; /* the world point */
} Callout;

enum { MAX_CALLOUTS = 32, CALLOUT_LINES = 8 };
static Callout s_callouts[MAX_CALLOUTS];
static int s_callout_count;

static float bits_to_float(uint32_t bits) {
    union { uint32_t u; float f; } value = {bits};
    return value.f;
}

static Widget *find_widget(uint32_t address) {
    if (!address || !sr_inrange(address) || !sr_inrange(address + WIDGET_COMMANDS + 3u)) return NULL;
    for (int i = 0; i < s_widget_count; i++)
        if (s_widgets[i].address == address) return &s_widgets[i];
    /* Full of widgets from earlier stages: the live ones come back within a frame. */
    if (s_widget_count == MAX_WIDGETS) s_widget_count = 0;
    s_widgets[s_widget_count] = (Widget){address, 0, 0.0f, 0.0f};
    return &s_widgets[s_widget_count++];
}

static const char *layout_name(uint32_t layout) {
    uint64_t hash = 0xcbf29ce484222325u;
    if (!sr_inrange(layout) || !sr_inrange(layout + LAYOUT_HEADER_SIZE - 1u)) return NULL;
    for (uint32_t i = 0; i < LAYOUT_HEADER_SIZE; i++)
        hash = (hash ^ MEM_R8(layout + i)) * 0x100000001b3u;
    for (size_t i = 0; i < sizeof(s_layouts) / sizeof(s_layouts[0]); i++)
        if (s_layouts[i].header == hash) return s_layouts[i].name;
    return NULL;
}

/* mgp_main:0x0889b994, once a frame for every live widget. $4 = widget. */
void sr_mga_ui_widget_update_hook(CpuState *s) {
    (void)find_widget(s->r[4]);
}

/* The object behind a handle {salt << 28 | address >> 4, serial}, or 0. */
static uint32_t object_at(uint32_t handle_address, uint32_t size) {
    uint32_t handle, object;
    if (!sr_inrange(handle_address) || !sr_inrange(handle_address + 7u)) return 0u;
    handle = MEM_R32(handle_address);
    object = handle << 4;
    if (!object || !sr_inrange(object) || !sr_inrange(object + size - 1u) ||
        MEM_R32(object + 0x18u) != handle ||
        MEM_R32(object + 0x1cu) != MEM_R32(handle_address + 4u))
        return 0u;
    return object;
}

/* The sign over an enemy that calls for help. Stage code places it, at an address that differs from
 * stage to stage, so its place is read from the layout: one element has the projected point. */
static int enemy_sign_point(uint32_t widget, float *x, float *y) {
    uint32_t count = MEM_R32(widget + WIDGET_ELEMENT_COUNT);
    uint32_t elements = MEM_R32(widget + WIDGET_ELEMENTS);
    for (uint32_t i = 1; i <= count && i < 64u; i++) {
        uint32_t element;
        if (!sr_inrange(elements + i * 4u) || !sr_inrange(elements + i * 4u + 3u)) return 0;
        element = MEM_R32(elements + i * 4u);
        if (!sr_inrange(element) || !sr_inrange(element + ELEMENT_POSITION + 3u)) continue;
        if ((MEM_R32(element + ELEMENT_NAME) & 0xffffffu) != ENEMY_SIGN_ROOT) continue;
        *x = (float)(int16_t)MEM_R16(element + ELEMENT_POSITION) / 16.0f;
        *y = (float)(int16_t)MEM_R16(element + ELEMENT_POSITION + 2u) / 16.0f;
        return 1;
    }
    return 0;
}

/* mgp_main:0x08887d90, before a node's 2D commands are drawn. $4 = commands, $16 = node. */
void sr_mga_ui_node_begin_hook(CpuState *s) {
    uint32_t commands = s->r[4], node = s->r[16];
    uint32_t context = MEM_R32(GU_CONTEXT_PTR), priority;
    const Font *font;
    const char *name = NULL;
    SrUiWidget tag = {0};
    if (!sr_inrange(node) || !sr_inrange(node + NODE_COMMANDS + 3u) ||
        MEM_R32(node + NODE_COMMANDS) != commands || !sr_inrange(context) ||
        !sr_inrange(context + 7u))
        return;
    for (int i = 0; i < s_widget_count && !name; i++) {
        const Widget *widget = &s_widgets[i];
        if (MEM_R32(widget->address + WIDGET_NODE) != node ||
            MEM_R32(widget->address + WIDGET_COMMANDS) != commands)
            continue;
        name = layout_name(MEM_R32(widget->address + WIDGET_LAYOUT));
        tag.has_anchor = widget->has_anchor;
        tag.anchor_x = widget->x;
        tag.anchor_y = widget->y;
        if (name && !strcmp(name, "lay_enehelp"))
            tag.has_anchor = enemy_sign_point(widget->address, &tag.anchor_x, &tag.anchor_y);
    }
    for (int i = 0; i < s_callout_count && !name; i++) {
        if (s_callouts[i].node != node) continue;
        name = "callout";
        tag.has_anchor = 1;
        tag.anchor_x = s_callouts[i].x;
        tag.anchor_y = s_callouts[i].y;
    }
    /* Nodes without a layout are told apart by their drawing order. */
    priority = MEM_R32(node + NODE_PRIORITY) >> 16 & 0xffffu;
    if (name) snprintf(tag.name, sizeof(tag.name), "%s", name);
    else snprintf(tag.name, sizeof(tag.name), "node_%02x", priority);
    sr_ui_widget_begin(MEM_R32(context), MEM_R32(context + 4u), &tag);

    font = name ? NULL : priority == s_font_a.priority ? &s_font_a
                     : priority == s_font_b.priority ? &s_font_b : NULL;
    for (int i = 0; font && i < font->count; i++) {
        const Popup *popup = &font->popups[i];
        SrUiWidget part = {"popup", 1, popup->x, popup->y};
        sr_ui_widget_part(popup->box, &part);
    }
}

/* mgp_main:0x0880f1c4: the 2D nodes are drawn, and both text buffers start again. */
void sr_mga_ui_text_reset_hook(CpuState *s) {
    (void)s;
    s_font_a.count = s_font_b.count = 0;
    s_callout_count = 0;
}

static void note_callout(uint32_t node, float x, float y) {
    if (node && s_callout_count < MAX_CALLOUTS) s_callouts[s_callout_count++] = (Callout){node, x, y};
}

/* mgp_main:0x08861d08: a callout has projected its world point. $17 = callout, sp+0/4 = x, y. */
void sr_mga_ui_callout_hook(CpuState *s) {
    uint32_t callout = s->r[17], sp = s->r[29], lines;
    float x = bits_to_float(MEM_R32(sp)), y = bits_to_float(MEM_R32(sp + 4u));
    if (!sr_inrange(callout) ||
        !sr_inrange(callout + CALLOUT_LINE_FIRST + CALLOUT_LINES * CALLOUT_LINE_STRIDE - 1u))
        return;
    lines = MEM_R32(callout + CALLOUT_LINE_COUNT);
    for (uint32_t i = 0; i < lines && i < CALLOUT_LINES; i++) {
        uint32_t text = object_at(callout + CALLOUT_LINE_FIRST + i * CALLOUT_LINE_STRIDE,
                                  TEXT_BACKING_NODE + 4u);
        uint32_t glyphs, buffer;
        if (!text) continue;
        note_callout(MEM_R32(text + TEXT_BACKING_NODE), x, y);
        glyphs = object_at(text + TEXT_GLYPHS, GLYPHS_BUFFER + 4u);
        buffer = glyphs ? MEM_R32(glyphs + GLYPHS_BUFFER) : 0u;
        if (buffer) note_callout(buffer + BUFFER_NODE, x, y);
    }
}

/* mgp_main:0x08844724: a popup has projected its world point. sp+0/4 = x, y. */
void sr_mga_ui_popup_point_hook(CpuState *s) {
    s_popup_x = bits_to_float(MEM_R32(s->r[29]));
    s_popup_y = bits_to_float(MEM_R32(s->r[29] + 4u));
}

static void note_popup(Font *font, const CpuState *s, uint32_t text) {
    int columns = 0, widest = 0, lines = 1;
    Popup *popup;
    if (font->count == MAX_POPUPS) return;
    for (uint32_t i = 0; i < MAX_TEXT && sr_inrange(text + i); i++) {
        uint8_t c = MEM_R8(text + i);
        if (!c) break;
        columns = c == '\n' ? 0 : columns + 1;
        lines += c == '\n';
        if (columns > widest) widest = columns;
    }
    popup = &font->popups[font->count++];
    popup->box[0] = (float)(int32_t)s->r[4];
    popup->box[1] = (float)(int32_t)s->r[5];
    popup->box[2] = popup->box[0] + (float)(widest * FONT_ADVANCE + FONT_WIDTH - FONT_ADVANCE);
    popup->box[3] = popup->box[1] + (float)(lines * FONT_HEIGHT);
    popup->x = s_popup_x;
    popup->y = s_popup_y;
}

/* mgp_main:0x08844904 and 0x08844990: it is about to print. $4, $5 = x, y; $17 = text. */
void sr_mga_ui_popup_a_hook(CpuState *s) {
    note_popup(&s_font_a, s, s->r[17]);
}
void sr_mga_ui_popup_b_hook(CpuState *s) {
    note_popup(&s_font_b, s, s->r[17]);
}

/* mgp_main:0x08819be4: what a unit is up to, printed centred on the unit. $4, $5 = x, y; $18 =
 * text; sp+0/4 = the projected point. */
void sr_mga_ui_unit_text_hook(CpuState *s) {
    sr_mga_ui_popup_point_hook(s);
    note_popup(&s_font_b, s, s->r[18]);
}

/* mgp_main:0x08887dec, after them. */
void sr_mga_ui_node_end_hook(CpuState *s) {
    uint32_t context = MEM_R32(GU_CONTEXT_PTR);
    (void)s;
    if (sr_inrange(context) && sr_inrange(context + 7u)) sr_ui_widget_end(MEM_R32(context + 4u));
}

static void set_anchor(uint32_t address, float x, float y) {
    Widget *widget = find_widget(address);
    if (!widget) return;
    widget->has_anchor = 1;
    widget->x = x;
    widget->y = y;
}

/* mgp_main:0x0885e668: a unit panel has projected its unit. $17 = panel, sp+0/4 = x, y. */
void sr_mga_ui_unit_panel_hook(CpuState *s) {
    uint32_t panel = s->r[17], sp = s->r[29], life;
    float x = bits_to_float(MEM_R32(sp)), y = bits_to_float(MEM_R32(sp + 4u));
    if (!sr_inrange(panel) || !sr_inrange(panel + PANEL_LIFE_BAR + 7u)) return;
    set_anchor(MEM_R32(panel + PANEL_WIDGET), x, y);
    /* Its life bar is a separate object. */
    life = object_at(panel + PANEL_LIFE_BAR, PANEL_WIDGET + 4u);
    if (life) set_anchor(MEM_R32(life + PANEL_WIDGET), x, y);
}

/* mgp_main:0x0885dc58: the stance list has its place, (24, -10) from the cell marker it hangs
 * on. $17 = list, sp+0/4 = x, y. */
void sr_mga_ui_stance_list_hook(CpuState *s) {
    uint32_t list = s->r[17], sp = s->r[29];
    if (!sr_inrange(list) || !sr_inrange(list + PANEL_WIDGET + 3u)) return;
    set_anchor(MEM_R32(list + PANEL_WIDGET), bits_to_float(MEM_R32(sp)) - 24.0f,
               bits_to_float(MEM_R32(sp + 4u)) + 10.0f);
}
