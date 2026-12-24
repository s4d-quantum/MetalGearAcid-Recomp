#include "turn_speed.h"

#include "platform.h"
#include "recomp.h"
#include "speed_control.h"

#include <stdio.h>
#include <stdlib.h>

/* The game has a fast mode of its own while this is held. */
#define PAD_TRIANGLE 0x1000u

static int guest_read(void *context, uint32_t address, void *out, uint32_t size) {
    uint8_t *bytes = (uint8_t *)out;
    (void)context;
    if (!sr_inrange(address) || !sr_inrange(address + size - 1u)) return 0;
    for (uint32_t i = 0; i < size; i++) bytes[i] = sr_r8(address + i);
    return 1;
}

static int turn_policy(void) {
    static int log = -1;
    static MgaTurnWait previous = MGA_WAIT_PLAYER;
    MgaTurnWait wait = mga_turn_wait(guest_read, NULL);
    if (log < 0) log = getenv("SR_TURN_LOG") ? 1 : 0;
    if (log && wait != previous) {
        static const char *const names[] = {"player", "action", "between", "others"};
        fprintf(
            stderr, "TURN present=%u vblank=%llu ms=%llu wait=%s\n", sr_present_count(),
            (unsigned long long)sr_speed_state()->vblanks,
            (unsigned long long)(sr_time_now() / (sr_time_frequency() / 1000u)), names[wait]);
    }
    previous = wait;
    return wait != MGA_WAIT_PLAYER;
}

void sr_mga_turn_speed_install(void) {
    sr_speed_set_policy(turn_policy, PAD_TRIANGLE);
}
