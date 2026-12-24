#include "turn_speed.h"

#include <string.h>

/* mgp_main, relocated. Evidence: docs/re/turn_manager.md, docs/re/ui_cursor_state.md. */
#define GAME_CTX_PTR 0x089a91b8u
#define MODE_FLAGS_A 0x089c939cu
#define MODE_FLAGS_B 0x089c93a0u
#define SCENE_WORD 0x089c93c8u
#define MODAL_A 0x089c0df8u
#define MODAL_B 0x089c0dfcu
#define MODE_NOT_PLAYING 0xfa000000u /* the game's own fast mode and its menu input respect these */

#define MODE_MULTIPLAYER 0x00300000u

#define CTX_MENUS 0x40u
#define CTX_TURN_STEP 0x68u
#define CTX_TURN_ENTRY 0x270u
#define CTX_FLAGS 0x2bcu
#define CTX_BUSY 0x001u    /* an action holds one of the eight busy timers */
#define CTX_NO_PAD 0x200u

#define ENTRY_ACTOR 0x04u
#define ENTRY_KIND 0x0au   /* 0 = a unit */

#define MENU_NEXT 0x4cu
#define MENU_UNIT 0x50u
#define MENU_STATE 0x124u
#define MENU_SUB 0x454u
#define UNIT_SIDE 0x5cu    /* 0 = player */

enum { STEP_ACTING = 1, STEP_LAST = 5, MAX_MENUS = 64 };
enum { STATE_FACING = 7, STATE_ATTACK = 9, STATE_LINK = 17, STATE_PHASE = 18, SUB_WALK = 2 };

typedef struct Reader {
    MgaTurnReadFn read;
    void *context;
    int failed;
} Reader;

static uint32_t rd(Reader *r, uint32_t address, uint32_t size) {
    uint8_t bytes[4] = {0};
    if (!address || !r->read(r->context, address, bytes, size)) {
        r->failed = 1;
        return 0;
    }
    return bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

/* The player's unit has its order and is carrying it out. */
static int player_acts(Reader *r, uint32_t ctx, uint32_t unit) {
    uint32_t menu = rd(r, ctx + CTX_MENUS, 4);
    if (rd(r, ctx + CTX_FLAGS, 4) & CTX_BUSY) return 1;
    for (int i = 0; menu && i < MAX_MENUS && !r->failed; i++) {
        if (rd(r, menu + MENU_UNIT, 4) == unit) {
            uint32_t state = rd(r, menu + MENU_STATE, 2);
            return state == STATE_ATTACK || state == STATE_LINK || state == STATE_PHASE ||
                   (state == STATE_FACING && rd(r, menu + MENU_SUB, 2) >= SUB_WALK);
        }
        menu = rd(r, menu + MENU_NEXT, 4);
    }
    return 0;
}

/* Neither a scene nor a dialogue runs. */
static int playing(Reader *r) {
    return !((rd(r, MODE_FLAGS_A, 4) | rd(r, MODE_FLAGS_B, 4)) & MODE_NOT_PLAYING) &&
           !rd(r, SCENE_WORD, 4) && !rd(r, MODAL_A, 4) && !rd(r, MODAL_B, 4);
}

int mga_turn_in_battle(MgaTurnReadFn read, void *context) {
    Reader r = {read, context, 0};
    uint32_t ctx = rd(&r, GAME_CTX_PTR, 4), step;
    if (!ctx || !playing(&r) ||
        ((rd(&r, MODE_FLAGS_A, 4) | rd(&r, MODE_FLAGS_B, 4)) & MODE_MULTIPLAYER))
        return 0;
    step = rd(&r, ctx + CTX_TURN_STEP, 4);
    return rd(&r, ctx + CTX_TURN_ENTRY, 4) && step >= STEP_ACTING && step <= STEP_LAST && !r.failed;
}

MgaTurnWait mga_turn_wait(MgaTurnReadFn read, void *context) {
    Reader r = {read, context, 0};
    uint32_t ctx = rd(&r, GAME_CTX_PTR, 4), step, entry, actor;
    MgaTurnWait wait = MGA_WAIT_OTHERS;
    if (!ctx) return MGA_WAIT_PLAYER;
    if (!playing(&r) || (rd(&r, ctx + CTX_FLAGS, 4) & CTX_NO_PAD)) return MGA_WAIT_PLAYER;
    step = rd(&r, ctx + CTX_TURN_STEP, 4);
    entry = rd(&r, ctx + CTX_TURN_ENTRY, 4);
    if (r.failed || !entry || step < STEP_ACTING || step > STEP_LAST) return MGA_WAIT_PLAYER;
    if (step > STEP_ACTING) return MGA_WAIT_BETWEEN;
    actor = rd(&r, entry + ENTRY_ACTOR, 4);
    if (rd(&r, entry + ENTRY_KIND, 1) == 0 && rd(&r, actor + UNIT_SIDE, 1) == 0)
        wait = player_acts(&r, ctx, actor) ? MGA_WAIT_ACTION : MGA_WAIT_PLAYER;
    return r.failed ? MGA_WAIT_PLAYER : wait;
}
