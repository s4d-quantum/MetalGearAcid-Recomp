#ifndef MGA_TURN_SPEED_H
#define MGA_TURN_SPEED_H

#include <stdint.h>

/* When the turn speed-up may run (P1.4-T1): during the other side's turns, between turns, and
 * while the player's unit acts on an order. Never in dialogue or scripted scenes, and never while
 * the card menu takes input. The turn manager is described in docs/re/turn_manager.md of the
 * acid-remix repository. */

/* Copies size bytes of guest memory; returns 0 when the range is not readable. */
typedef int (*MgaTurnReadFn)(void *context, uint32_t address, void *out, uint32_t size);

typedef enum MgaTurnWait {
    MGA_WAIT_PLAYER,   /* the player's move, a scene, or no battle: normal speed */
    MGA_WAIT_ACTION,   /* the player's unit walks, attacks, ... */
    MGA_WAIT_BETWEEN,  /* the next unit is being picked */
    MGA_WAIT_OTHERS,   /* somebody else's turn */
} MgaTurnWait;

MgaTurnWait mga_turn_wait(MgaTurnReadFn read, void *context);

/* A single-player battle runs and no scene or dialogue has taken over, whoever is waited for. */
int mga_turn_in_battle(MgaTurnReadFn read, void *context);

/* Registers the policy with the runtime (turn_speed_host.c). */
void sr_mga_turn_speed_install(void);

#endif
