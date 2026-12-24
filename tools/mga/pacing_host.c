#include "graphics_config.h"
#include "pacing.h"
#include "recomp.h"
#include "turn_speed.h"

#include <stdlib.h>

/* mgp_main, relocated. Evidence: docs/re/action_pacing.md, docs/re/turn_manager.md. */
#define GAME_CTX_PTR 0x089a91b8u
#define FRAME_TICKS 0x089429b8u
#define NEXT_TASK 0x089b4228u      /* the scheduler reads it after each task */
#define CAMERA_FACTOR 0x08934784u

#define CTX_STEP 0x68u
#define CTX_ENTRY 0x270u
#define CTX_PAUSE 0x274u
#define CTX_TIMERS 0x27cu
#define CTX_TIMER_OWNERS 0x29cu
#define CTX_FLAGS 0x2bcu
#define ENTRY_UNIT 0x04u
#define ENTRY_KIND 0x0au
#define UNIT_STATE 0x2ecu
#define UNIT_COUNTER 0xc40u
#define UNIT_COST_DISPLAY 0xd10u
#define NOTICE_FLAGS 0x08u

enum { STEP_ACTING = 1, STEP_AFTER = 2, STEP_BEFORE = 4, STEP_START = 5 };
enum { STATE_WALK = 1, STATE_AFTER_ACTION = 14, TIMERS = 8 };
#define NOTICE_STOPS_GAME 0x10u
#define FLAG_BUSY 1u
#define OWNER_ACTION 0x4db62bu
#define OWNER_COUNTER 0x35a87cu

static int guest_read(void *context, uint32_t address, void *out, uint32_t size) {
    uint8_t *bytes = (uint8_t *)out;
    (void)context;
    if (!sr_inrange(address) || !sr_inrange(address + size - 1u)) return 0;
    for (uint32_t i = 0; i < size; i++) bytes[i] = sr_r8(address + i);
    return 1;
}

/* 1 outside battles, in scenes and in multiplayer. SR_PACE_FROM=<present> is for tests: a shorter
 * pause moves the frames that read the pad, and scripted input before the tested action would miss. */
static unsigned pace_of(int group) {
    static long from = -1;
    unsigned pace = sr_graphics_effective_pace(group);
    if (from < 0) {
        const char *text = getenv("SR_PACE_FROM");
        from = text ? strtol(text, NULL, 10) : 0;
        if (from < 0) from = 0;
    }
    return pace > 1u && sr_present_count() >= (uint32_t)from && mga_turn_in_battle(guest_read, NULL) ? pace : 1u;
}

static float read_float(uint32_t address) {
    union { uint32_t u; float f; } value = {MEM_R32(address)};
    return value.f;
}

static void approach(uint32_t address, uint32_t goal, float factor, unsigned pace) {
    union { uint32_t u; float f; } value;
    value.f = mga_pace_approach(read_float(address), read_float(goal), factor, pace);
    MEM_W32(address, value.u);
}

static void countdown(uint32_t address, unsigned pace) {
    MEM_W32(address, (uint32_t)mga_pace_countdown(
        (int32_t)MEM_R32(address), (int32_t)MEM_R32(FRAME_TICKS), pace));
}

/* mgp_main:0x0881a048, a unit's update. $4 = unit. A walking unit is put next in line again, so it
 * takes the same steps as without this, more of them per frame. */
void sr_mga_pace_unit_hook(CpuState *s) {
    static MgaPaceRepeat repeat;
    uint32_t unit = s->r[4];
    unsigned pace = pace_of(SR_PACE_MOVE);
    if ((pace > 1u || repeat.unit) &&
        mga_pace_repeat(&repeat, unit, MEM_R16(unit + UNIT_STATE) == STATE_WALK, pace))
        MEM_W32(NEXT_TASK, unit);
}

/* mgp_main:0x088fb2a8, the weapon close-up. $2 = time left, $3 = frame time. */
void sr_mga_pace_cutin_hook(CpuState *s) {
    s->r[2] = (uint32_t)mga_pace_countdown(
        (int32_t)s->r[2], (int32_t)s->r[3], pace_of(SR_PACE_CUTIN));
}

/* mgp_main:0x08861488, card names shown over the scene. $2 = frames left, $17 = the notice. */
void sr_mga_pace_notice_hook(CpuState *s) {
    if (MEM_R32(s->r[17] + NOTICE_FLAGS) & NOTICE_STOPS_GAME)
        s->r[2] = (uint32_t)mga_pace_countdown((int32_t)s->r[2], 1, pace_of(SR_PACE_CUTIN));
}

/* mgp_main:0x08809c4c, the camera following its goal. $16 = its look-at point, $18 = its position. */
void sr_mga_pace_camera_hook(CpuState *s) {
    unsigned pace = pace_of(SR_PACE_CAMERA);
    uint32_t look_at = s->r[16], position = s->r[18];
    uint32_t goal = MEM_R32(look_at - 0x28u);
    float factor = read_float(CAMERA_FACTOR);
    if (pace <= 1u) return;
    for (uint32_t i = 0; i < 12u; i += 4u) {
        approach(position + i, goal + 0x10u + i, factor, pace);
        approach(look_at + i, goal + 0x20u + i, factor, pace);
    }
    approach(look_at + 0x1cu, goal + 0x3cu, factor, pace);
}

/* mgp_main:0x0882fb74, the cost shown on a unit's panel. $18 = unit, $20 = its real cost. */
void sr_mga_pace_cost_hook(CpuState *s) {
    uint32_t state = s->r[18] + UNIT_COST_DISPLAY;
    unsigned pace = pace_of(SR_PACE_WAIT);
    if (pace > 1u)
        MEM_W32(state, (uint32_t)mga_pace_cost_display(
            (int32_t)MEM_R32(state), (int32_t)s->r[20], pace));
}

/* mgp_main:0x08810708, the turn manager's update. $4 = the game context. */
void sr_mga_pace_turn_hook(CpuState *s) {
    uint32_t ctx = s->r[4], step = MEM_R32(ctx + CTX_STEP), entry, unit;
    unsigned pace = pace_of(SR_PACE_WAIT);
    if (pace <= 1u) return;
    if (step == STEP_BEFORE || step == STEP_START ||
        (step == STEP_AFTER && !(MEM_R32(ctx + CTX_FLAGS) & FLAG_BUSY)))
        countdown(ctx + CTX_PAUSE, pace);
    entry = MEM_R32(ctx + CTX_ENTRY);
    if (step != STEP_ACTING || MEM_R8(entry + ENTRY_KIND) != 0) return;
    unit = MEM_R32(entry + ENTRY_UNIT);
    if (MEM_R16(unit + UNIT_STATE) != STATE_AFTER_ACTION) return;
    /* The attack is over and only its timers run on. */
    MEM_W32(unit + UNIT_COUNTER,
            MEM_R32(unit + UNIT_COUNTER) + (pace - 1u) * MEM_R32(FRAME_TICKS));
    for (uint32_t i = 0; i < TIMERS; i++) {
        uint32_t owner = MEM_R32(ctx + CTX_TIMER_OWNERS + 4u * i);
        if (owner == OWNER_ACTION || owner == OWNER_COUNTER)
            countdown(ctx + CTX_TIMERS + 4u * i, pace);
    }
}
