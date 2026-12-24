#ifndef MGA_PACING_H
#define MGA_PACING_H

#include <stdint.h>

/* Shorter waits inside the game's own logic (P1.4-T2). Unlike the turn speed-up, the clock and
 * everything that is not named here keep their speed. pace is 1 (unchanged) or more. Where each
 * number lives and what it does: docs/re/action_pacing.md of the acid-remix repository. */

/* A counter the game is about to lower by step and which ends below 1. Returns the value to lower. */
int32_t mga_pace_countdown(int32_t value, int32_t step, unsigned pace);

/* The unit panel's cost display, which counts one point every two frames towards target. */
int32_t mga_pace_cost_display(int32_t state, int32_t target, unsigned pace);

/* A value the game moves by factor of its distance to goal every frame, before the game does it. */
float mga_pace_approach(float value, float goal, float factor, unsigned pace);

/* How often one unit's update still has to run in this frame. */
typedef struct MgaPaceRepeat {
    uint32_t unit;
    unsigned left;
} MgaPaceRepeat;

/* Called at the start of each update. Returns 1 when the same unit is to be updated once more. */
int mga_pace_repeat(MgaPaceRepeat *repeat, uint32_t unit, int walking, unsigned pace);

#endif
