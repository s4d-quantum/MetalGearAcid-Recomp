#ifndef MGA_MOUSE_CONTROL_H
#define MGA_MOUSE_CONTROL_H

#include "pointer_input.h"

#include <stdint.h>

/* Mouse control for the card menu (P1.3-T7, P1.3-T10), by input synthesis: read the game's
 * cursor from guest RAM, press the D-pad until it reaches what the player pointed at, then confirm.
 * RAM layout, input gates and geometry: docs/re/ui_cursor_state.md in the acid-remix repo. */

/* Copies size bytes of guest memory; returns 0 when the range is not readable. */
typedef int (*MgaMouseReadFn)(void *context, uint32_t address, void *out, uint32_t size);
/* Converts a frame position (0..1) to the 480x272 coordinates of the HUD widget that the game
 * draws in box {x0, y0, x1, y1}, which the widescreen UI layer may have moved. widget is the name
 * of its layout (ui_widgets.c). */
typedef void (*MgaMouseHudMapFn)(
    void *context, const SrPointerState *pointer, const char *widget, const float box[4],
    float *x, float *y);

typedef struct MgaMouseHost {
    MgaMouseReadFn read;
    MgaMouseHudMapFn hud_map;   /* NULL = plain 480x272 */
    void *context;
} MgaMouseHost;

typedef enum MgaMouseIntentKind {
    MGA_INTENT_NONE,
    MGA_INTENT_CARD,
    MGA_INTENT_CELL,
    MGA_INTENT_FACING,
    MGA_INTENT_ROW,
    MGA_INTENT_TARGET,
} MgaMouseIntentKind;

typedef enum MgaMousePlay { MGA_PLAY_IDLE, MGA_PLAY_HOLD, MGA_PLAY_GAP } MgaMousePlay;

enum { MGA_MOUSE_MAX_BLOCKED = 32 };

typedef struct MgaMouse {
    MgaMouseIntentKind intent;
    int confirm;              /* press CIRCLE once the cursor has arrived */
    int target;               /* card index, facing, list row or attack candidate */
    int option;               /* 0 use, 1 move, -1 leave as is */
    uint32_t cell;            /* target cell address */
    uint32_t list;            /* the list that target is a row of */
    uint32_t object;          /* the target object of an attack candidate */
    uint32_t blocked[MGA_MOUSE_MAX_BLOCKED][2]; /* edges the game refused on this move */
    int blocked_count;
    int wheel;                /* notches still to play back */
    /* the press being played, and what it was meant to change */
    uint32_t press;
    MgaMousePlay play;
    int play_samples;
    uint32_t play_since;      /* pad_reads when this part of the press began */
    uint32_t pad_reads;
    int tries;
    uint32_t before;
    uint32_t step_from, step_to;
    uint32_t idle;            /* samples since the intent last made progress */
} MgaMouse;

void mga_mouse_reset(MgaMouse *mouse);
/* One controller sample. Returns the pad buttons the game should see. */
uint32_t mga_mouse_sample(
    MgaMouse *mouse, const MgaMouseHost *host,
    const SrPointerState *pointer, uint32_t buttons);

/* Registers the live handler with the runtime (mouse_control_host.c). */
void sr_mga_mouse_install(void);

#endif
