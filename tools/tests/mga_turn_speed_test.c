#include "audio_compress.h"
#include "frame_skip.h"
#include "speed_control.h"
#include "turn_speed.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void check(const char *name, int ok) {
    if (ok) return;
    fprintf(stderr, "FAIL: %s\n", name);
    failures++;
}

/* The live policy is not used here. */
unsigned sr_graphics_effective_turn_speed(void) { return 1u; }
void sched_set_rate(unsigned rate) { (void)rate; }

static void test_step(void) {
    SrSpeedState s = {0};
    const uint32_t circle = 0x2000u, triangle = 0x1000u;
    check("normal speed while the player is on", sr_speed_step(&s, 4, 0, 0, 0, triangle) == 1);
    check("the confirming press does not cancel",
          sr_speed_step(&s, 4, 0, circle, 0, triangle) == 1 &&
          sr_speed_step(&s, 4, 1, circle, 0, triangle) == 4);
    check("release does not cancel", sr_speed_step(&s, 4, 1, 0, 0, triangle) == 4);
    check("ignored button", sr_speed_step(&s, 4, 1, triangle, 0, triangle) == 4);
    check("a press cancels at once", sr_speed_step(&s, 4, 1, circle, 0, triangle) == 1);
    check("and until the span ends", sr_speed_step(&s, 4, 1, 0, 0, triangle) == 1);
    check("next span", sr_speed_step(&s, 4, 0, 0, 0, triangle) == 1 &&
          sr_speed_step(&s, 4, 1, 0, 0, triangle) == 4);
    check("a click cancels", sr_speed_step(&s, 4, 1, 0, 1, triangle) == 1);
    check("telemetry", s.spans == 2 && s.cancels == 2 && s.fast_vblanks == 4 &&
          s.span_vblanks == 7);
    check("setting 1 is off", sr_speed_step(&s, 1, 0, 0, 1, 0) == 1 &&
          sr_speed_step(&s, 1, 1, 0, 1, 0) == 1);
}

static void test_frames(void) {
    enum { A = 0x04000000, B = 0x04044000, SHADOW = 0x04088000 };
    SrFrameSkip s = {0};
    s.period = 16;
    check("unknown target", !sr_frame_skip_draw(&s, A, 1, 0) &&
          !sr_frame_skip_drop(&s, A, 1, 0));
    sr_frame_skip_flip(&s, A, 0);
    sr_frame_skip_flip(&s, B, 0);
    check("first frame is drawn", !sr_frame_skip_draw(&s, A & 0x1fffffu, 1, 100));
    sr_frame_skip_flip(&s, A, 170);
    check("the next one is left out", sr_frame_skip_draw(&s, B, 1, 171));
    check("the first is presented", !sr_frame_skip_drop(&s, A, 1, 172));
    check("once", sr_frame_skip_drop(&s, A, 1, 173));
    check("repeats at normal speed", !sr_frame_skip_drop(&s, A, 0, 173));
    check("other targets are drawn", !sr_frame_skip_draw(&s, SHADOW, 1, 174));
    check("a frame is left out whole", sr_frame_skip_draw(&s, B, 1, 900));
    sr_frame_skip_flip(&s, B, 200);
    check("nor presented, fast or not",
          sr_frame_skip_drop(&s, B, 1, 201) && sr_frame_skip_drop(&s, B, 0, 201));
    check("not for ever", !sr_frame_skip_drop(&s, B, 0, 240 + 15 * 16));
    check("drawing took 70, so rest 70", sr_frame_skip_draw(&s, A, 1, 239));
    sr_frame_skip_flip(&s, A, 239);
    check("then draw", !sr_frame_skip_draw(&s, B, 1, 240) &&
          !sr_frame_skip_drop(&s, B, 0, 241));
    sr_frame_skip_flip(&s, B, 241);
    check("a cheap frame rests one refresh", sr_frame_skip_draw(&s, A, 1, 256));
    sr_frame_skip_flip(&s, A, 256);
    sr_frame_skip_presented(&s, 256, 300);
    check("a slow present counts", s.next == 300 + 44 + 1);
    check("normal speed draws all", !sr_frame_skip_draw(&s, B, 0, 242));
    check("frame telemetry", s.drawn == 2 && s.skipped == 3);
}

/* ---- audio ---- */

enum { BLOCK = 700, BLOCKS = 120 };

static int16_t tone(int frame) {
    return (int16_t)(12000.0 * sin(2.0 * 3.14159265358979 * 441.0 * frame / 44100.0));
}

static int zero_crossings(const int16_t *x, int frames) {
    int n = 0;
    for (int i = 1; i < frames; i++) n += x[2 * i - 2] < 0 && x[2 * i] >= 0;
    return n;
}

static void test_compress(void) {
    static int16_t in[BLOCK * 2], out[BLOCK * BLOCKS * 2];
    for (unsigned rate = 2; rate <= 8; rate++) {
        SrAudioCompress c = {0};
        int total = 0, input = 0, jump = 0, fast_end, crossings;
        for (int b = 0; b < BLOCKS; b++) {
            unsigned r = b >= 20 && b < 100 ? rate : 1u; /* normal, fast, normal */
            for (int i = 0; i < BLOCK; i++) in[2 * i] = in[2 * i + 1] = tone(input++);
            total += sr_audio_compress(&c, in, BLOCK, r, out + 2 * total);
        }
        fast_end = total - 20 * BLOCK;
        check("shortened by the rate",
              abs(fast_end - 20 * BLOCK - 80 * BLOCK / (int)rate) <= SR_COMPRESS_GRAIN);
        for (int i = 1; i < total; i++) {
            int d = abs(out[2 * i] - out[2 * i - 2]);
            if (d > jump) jump = d;
        }
        /* The steepest step of the tone itself is 754. */
        check("no click", jump < 1100);
        crossings = zero_crossings(out, total);
        check("pitch kept", abs(crossings - total / 100) <= total / 100 / 5);
    }
    {
        SrAudioCompress c = {0};
        for (int i = 0; i < BLOCK * 2; i++) in[i] = (int16_t)i;
        check("rate 1 copies", sr_audio_compress(&c, in, BLOCK, 1, out) == BLOCK &&
              memcmp(in, out, sizeof(in)) == 0);
        check("in place", sr_audio_compress(&c, in, BLOCK, 3, in) == BLOCK && in[9] == 9);
    }
}

/* ---- the game's turn manager ---- */

enum {
    CTX = 0x08900000, ENTRY = 0x08901000, UNIT = 0x08902000, MENU = 0x08903000,
    MENU2 = 0x08904000
};
static struct { uint32_t address, value; } s_words[32];
static int s_count;

static void put(uint32_t address, uint32_t value) {
    for (int i = 0; i < s_count; i++)
        if (s_words[i].address == address) { s_words[i].value = value; return; }
    s_words[s_count].address = address;
    s_words[s_count++].value = value;
}

static int fake_read(void *context, uint32_t address, void *out, uint32_t size) {
    uint32_t value = 0;
    (void)context;
    if (address < 0x08800000u || address >= 0x0a000000u) return 0;
    for (int i = 0; i < s_count; i++)
        if (s_words[i].address == (address & ~3u)) value = s_words[i].value >> (address & 3u) * 8u;
    for (uint32_t i = 0; i < size; i++) ((uint8_t *)out)[i] = (uint8_t)(value >> i * 8u);
    return 1;
}

static MgaTurnWait wait_now(void) { return mga_turn_wait(fake_read, NULL); }

static int battle_now(void) { return mga_turn_in_battle(fake_read, NULL); }

static void test_policy(void) {
    check("no battle", wait_now() == MGA_WAIT_PLAYER);
    put(0x089a91b8u, CTX);
    check("no turn entry", wait_now() == MGA_WAIT_PLAYER && !battle_now());
    put(CTX + 0x68, 1);
    put(CTX + 0x270, ENTRY);
    put(CTX + 0x40, MENU2);
    put(MENU2 + 0x4c, MENU);
    put(MENU2 + 0x50, UNIT + 0x500);
    put(MENU2 + 0x124, 9);
    put(MENU + 0x50, UNIT);
    put(ENTRY + 4, UNIT);
    put(MENU + 0x124, 2);
    check("hand", wait_now() == MGA_WAIT_PLAYER && battle_now());
    put(MENU + 0x124, 7);
    put(MENU + 0x454, 1);
    check("stance list", wait_now() == MGA_WAIT_PLAYER);
    put(MENU + 0x454, 2);
    check("walking", wait_now() == MGA_WAIT_ACTION);
    put(MENU + 0x124, 9);
    check("attacking", wait_now() == MGA_WAIT_ACTION);
    put(MENU + 0x124, 2);
    put(CTX + 0x2bc, 1);
    check("busy", wait_now() == MGA_WAIT_ACTION);
    put(CTX + 0x2bc, 0);
    put(CTX + 0x68, 4);
    check("between turns", wait_now() == MGA_WAIT_BETWEEN);
    put(CTX + 0x68, 6);
    check("multiplayer steps", wait_now() == MGA_WAIT_PLAYER && !battle_now());
    put(CTX + 0x68, 1);
    put(UNIT + 0x5c, 1);
    check("enemy turn", wait_now() == MGA_WAIT_OTHERS);
    put(0x089c93a0u, 0x08000000u);
    check("dialogue in an enemy turn", wait_now() == MGA_WAIT_PLAYER && !battle_now());
    put(0x089c93a0u, 0x00100000u);
    check("multiplayer", !battle_now());
    put(0x089c93a0u, 0);
    put(0x089c0dfcu, 1);
    check("message box", wait_now() == MGA_WAIT_PLAYER && !battle_now());
    put(0x089c0dfcu, 0);
    put(ENTRY + 4, 0x100);
    check("bad pointer", wait_now() == MGA_WAIT_PLAYER);
}

int main(void) {
    test_step();
    test_frames();
    test_compress();
    test_policy();
    if (failures) return 1;
    printf("turn speed tests passed\n");
    return 0;
}
