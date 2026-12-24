#include "pacing.h"

int32_t mga_pace_countdown(int32_t value, int32_t step, unsigned pace) {
    int64_t next = (int64_t)value - (int64_t)step * (pace - 1u);
    if (pace <= 1u || step <= 0 || value <= 1) return value;
    return next < 1 ? 1 : (int32_t)next;
}

/* The state is delay * 10000 (before), phase * 1000 + shown cost (counting), or a negative number of
 * frames (after). Steps that end a stage are left to the game, which has more to do there. */
int32_t mga_pace_cost_display(int32_t state, int32_t target, unsigned pace) {
    for (unsigned i = 1; i < pace; i++) {
        if (state < 0) {
            if (state >= -2) break;
            state++;
        } else if (state >= 10000) {
            if (state < 20000) break;
            state -= 10000;
        } else {
            int32_t shown = state % 1000;
            if (shown == target) break;
            if (state >= 1000)
                state = shown;
            else
                state = 1000 + (shown < target ? shown + 1 : shown - 1);
        }
    }
    return state;
}

float mga_pace_approach(float value, float goal, float factor, unsigned pace) {
    for (unsigned i = 1; i < pace; i++) value += (goal - value) * factor;
    return value;
}

int mga_pace_repeat(MgaPaceRepeat *repeat, uint32_t unit, int walking, unsigned pace) {
    if (repeat->unit != unit) {
        repeat->unit = unit;
        repeat->left = pace > 1u ? pace - 1u : 0u;
    }
    if (!walking || !repeat->left) {
        repeat->unit = 0;
        repeat->left = 0;
        return 0;
    }
    repeat->left--;
    return 1;
}
