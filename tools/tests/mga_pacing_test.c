#include "pacing.h"

#include <math.h>
#include <stdio.h>

static int failures;

static void check(const char *name, int ok) {
    if (ok) return;
    fprintf(stderr, "FAIL: %s\n", name);
    failures++;
}

/* Frames until the game's own rule (lower by step, act below 1) fires. */
static int frames_of_countdown(int32_t value, int32_t step, unsigned pace) {
    int frames = 0;
    do {
        value = mga_pace_countdown(value, step, pace) - step;
        frames++;
    } while (value >= 1 && frames < 1000);
    return frames;
}

static void test_countdown(void) {
    check("unchanged at 1", mga_pace_countdown(300, 10, 1) == 300);
    check("300 ticks take 30 frames", frames_of_countdown(300, 10, 1) == 30);
    check("half", frames_of_countdown(300, 10, 2) == 15);
    check("a quarter, rounded up", frames_of_countdown(300, 10, 4) == 8);
    check("the last frame is the game's", mga_pace_countdown(20, 10, 4) == 1);
    check("an idle counter stays", mga_pace_countdown(0, 10, 4) == 0 &&
          mga_pace_countdown(-10, 10, 4) == -10);
    check("no frame time", mga_pace_countdown(300, 0, 4) == 300);
}

/* The game's own step, as measured (docs/re/action_pacing.md). */
static int32_t game_cost_step(int32_t state, int32_t target) {
    int32_t shown = state % 1000, phase = state / 1000;
    if (state < 0) return state < -1 ? state + 1 : state;
    if (state >= 10000) return state - 10000;
    if (shown == target) return -8;
    if (!phase) shown += shown < target ? 1 : -1;
    return (phase ? 0 : 1000) + shown;
}

static int frames_of_cost(int32_t state, int32_t target, unsigned pace, int *shown_ok) {
    int frames = 0, last = -1;
    while (state != -1 && frames < 1000) {
        state = mga_pace_cost_display(state, target, pace);
        if (state >= 0) last = state % 1000;
        state = game_cost_step(state, target);
        if (state >= 0) last = state % 1000;
        frames++;
    }
    *shown_ok = last == target;
    return frames;
}

static void test_cost_display(void) {
    int shown, slow, fast;
    slow = frames_of_cost(80000, 6, 1, &shown);
    check("game's own pace", slow == 8 + 11 + 1 + 7 && shown);
    fast = frames_of_cost(80000, 6, 2, &shown);
    check("twice as fast", fast <= slow / 2 + 2 && shown);
    fast = frames_of_cost(80000, 6, 4, &shown);
    check("four times as fast", fast <= slow / 4 + 4 && shown);
    check("counts down too", frames_of_cost(12, 3, 4, &shown) < 12 && shown);
    check("never past the target", mga_pace_cost_display(5, 6, 4) == 1006);
    check("off", mga_pace_cost_display(-1, 6, 4) == -1);
}

static void test_approach(void) {
    float slow = 0.0f, fast = 0.0f;
    for (int i = 0; i < 12; i++) slow += (100.0f - slow) * 0.25f;
    for (int i = 0; i < 4; i++) {
        fast = mga_pace_approach(fast, 100.0f, 0.25f, 3);
        fast += (100.0f - fast) * 0.25f;
    }
    check("the same path in a third of the frames", fabsf(slow - fast) < 1e-4f);
    check("unchanged at 1", mga_pace_approach(3.0f, 100.0f, 0.25f, 1) == 3.0f);
}

static int updates(MgaPaceRepeat *repeat, uint32_t unit, int walking, unsigned pace) {
    int count = 1;
    while (mga_pace_repeat(repeat, unit, walking, pace)) count++;
    return count;
}

static void test_repeat(void) {
    MgaPaceRepeat repeat = {0};
    check("walks four steps", updates(&repeat, 0x100, 1, 4) == 4);
    check("each frame again", updates(&repeat, 0x100, 1, 4) == 4);
    check("others once", updates(&repeat, 0x200, 0, 4) == 1);
    check("normal pace", updates(&repeat, 0x100, 1, 1) == 1);
    check("arrives half-way", mga_pace_repeat(&repeat, 0x100, 1, 4) &&
          !mga_pace_repeat(&repeat, 0x100, 0, 4) && !repeat.unit);
    check("a unit gone half-way does not hold up the next",
          mga_pace_repeat(&repeat, 0x100, 1, 4) && updates(&repeat, 0x200, 1, 2) == 2);
}

int main(void) {
    test_countdown();
    test_cost_display();
    test_approach();
    test_repeat();
    if (failures) return 1;
    printf("pacing tests passed\n");
    return 0;
}
