#include "button_icons.h"
#include "button_prompts.h"
#include "input_config.h"

/* Every texture with a PSP button in it: the game's fonts have none. Hashes come from
 * tools/ui/button_prompts.py in the acid-remix repo, which also checks this table against a
 * disc; the places were measured on the images (docs/re/button_prompts.md there). */

#define CIRCLE SR_INPUT_CIRCLE
#define CROSS SR_INPUT_CROSS
#define SQUARE SR_INPUT_SQUARE
#define TRIANGLE SR_INPUT_TRIANGLE

#define BLACK 0xFF000000u
#define DARK 0xFF202020u
#define WHITE 0xFFFFFFFFu
#define LIGHT 0xFFE0E0E0u
#define GREY 0xFFC7C7C7u
#define RED 0xFF0000FFu
#define PURPLE 0xFFFC28B1u

/* White on a black disc, as most prompts are; the others say what differs. */
#define ON_BLACK(x, y, size, button, ink) \
    {x, y, size, size, button, SR_BUTTON_ICON_NO_RIM, 3, BLACK, ink, 0}
/* A ring with nothing in it but the symbol. */
#define IN_RING(x, y, size, button, ink, edge) \
    {x, y, size, size, button, 0, 3, SR_BUTTON_ICON_CLEAR, ink, edge}
#define ON_DARK_RING(x, y, button) {x, y, 16, 16, button, 1, 3, DARK, LIGHT, 0}
#define ON_LIGHT(x, y, button) {x, y, 12, 12, button, SR_BUTTON_ICON_NO_RIM, 3, LIGHT, BLACK, 0}
/* A letter among other text. */
#define LETTER(x, y, w, h, button, letters, ink, edge) \
    {x, y, w, h, button, SR_BUTTON_ICON_NO_RIM, letters, SR_BUTTON_ICON_CLEAR, ink, edge}

#define SPOTS(name, ...) static const SrButtonIconSpot name[] = {__VA_ARGS__}
SPOTS(s_card, ON_BLACK(2, 2, 24, CIRCLE, WHITE), ON_BLACK(152, 2, 24, CROSS, WHITE));
SPOTS(s_detail_square, IN_RING(1, 1, 30, SQUARE, WHITE, DARK));
SPOTS(s_detail_lr, LETTER(0, 1, 12, 15, SR_INPUT_L, 1, WHITE, BLACK),
      LETTER(21, 1, 14, 15, SR_INPUT_R, 1, WHITE, BLACK));
SPOTS(s_get_circle, IN_RING(2, 2, 28, CIRCLE, WHITE, 0));
SPOTS(s_get_square, IN_RING(2, 2, 28, SQUARE, WHITE, 0));
SPOTS(s_get_triangle, IN_RING(2, 2, 28, TRIANGLE, WHITE, 0));
SPOTS(s_get_cross, IN_RING(2, 2, 28, CROSS, WHITE, 0));
SPOTS(s_center, ON_BLACK(1, 1, 34, CROSS, WHITE));
SPOTS(s_talk_circle, ON_BLACK(1, 1, 22, CIRCLE, GREY));
SPOTS(s_talk_cross, ON_BLACK(1, 1, 22, CROSS, PURPLE));
SPOTS(s_talk_circle_red, ON_BLACK(1, 1, 22, CIRCLE, RED));
SPOTS(s_equip, ON_BLACK(2, 11, 24, CIRCLE, WHITE), ON_BLACK(2, 38, 24, CROSS, WHITE));
SPOTS(s_equip_cancel, ON_BLACK(2, 38, 24, CROSS, WHITE));
SPOTS(s_game_over, IN_RING(116, 15, 15, CIRCLE, WHITE, 0));
SPOTS(s_intermission, LETTER(43, 0, 15, 15, CROSS, 3, WHITE, 0));
SPOTS(s_map, ON_DARK_RING(30, 4, CIRCLE), ON_DARK_RING(30, 20, CROSS));
SPOTS(s_map_back, ON_DARK_RING(18, 4, CROSS));
SPOTS(s_message, ON_BLACK(2, 2, 24, CIRCLE, WHITE));
SPOTS(s_options, IN_RING(404, 249, 18, CROSS, DARK, 0));
SPOTS(s_result, IN_RING(100, 4, 15, CIRCLE, WHITE, 0));
SPOTS(s_target, ON_LIGHT(5, 16, CIRCLE), ON_LIGHT(5, 30, CROSS));
SPOTS(s_target_plain, ON_LIGHT(5, 3, CIRCLE), ON_LIGHT(5, 17, CROSS));
SPOTS(s_cube_l, LETTER(1, 0, 8, 12, SR_INPUT_L, 1, BLACK, 0));
SPOTS(s_cube_r, LETTER(0, 0, 8, 12, SR_INPUT_R, 1, BLACK, 0));

#define ROW(spots) (uint8_t)(sizeof(spots) / sizeof((spots)[0])), spots
static const SrButtonIconTexture s_textures[] = {
    {0x8be59e3d20213bb8u, 256, 32, 8, ROW(s_card)},
    {0x297d57f481a01c22u, 32, 32, 4, ROW(s_detail_square)},
    {0x3260f71438e7c448u, 160, 24, 4, ROW(s_detail_lr)},
    {0xa6b479a830754040u, 32, 32, 8, ROW(s_get_circle)},
    {0x35a8e08d5596aabeu, 32, 32, 8, ROW(s_get_square)},
    {0x31ce6c42ec986d33u, 32, 32, 8, ROW(s_get_triangle)},
    {0x728904207606a7e7u, 32, 32, 8, ROW(s_get_cross)},
    {0x8d450118491a8113u, 64, 40, 4, ROW(s_center)},
    {0xad045d15e9f04a3fu, 32, 24, 4, ROW(s_talk_circle)},
    {0xff034c7cc41d0444u, 32, 24, 8, ROW(s_talk_cross)},
    {0xa622def8bd597a9fu, 32, 24, 8, ROW(s_talk_circle_red)},
    {0x7e4bffa7a2a22460u, 128, 64, 8, ROW(s_equip)},
    {0xd8856fa8ca47318cu, 128, 64, 8, ROW(s_equip_cancel)},
    {0x588932a509b4efd9u, 160, 32, 4, ROW(s_game_over)},
    {0xada31101a5bd4d57u, 192, 16, 4, ROW(s_intermission)},
    {0xfb3628a4a45ed93fu, 128, 40, 4, ROW(s_map)},
    {0x0f9e418fe0b36157u, 96, 24, 4, ROW(s_map_back)},
    {0xdea9f5a0ebd80a6cu, 32, 32, 4, ROW(s_message)},
    {0xb1fbb1c2a25edcf4u, 480, 272, 4, ROW(s_options)},
    {0xad0bbcd04aa79040u, 160, 24, 4, ROW(s_result)},
    {0xd5014afbe94e1d2bu, 192, 48, 8, ROW(s_target)},
    {0xfe7c267cba759dd9u, 192, 48, 8, ROW(s_target)},
    {0xf4908ec53e0d0875u, 192, 32, 8, ROW(s_target_plain)},
    {0xa34954e2137e454fu, 32, 16, 4, ROW(s_cube_l)},
    {0xfc3e6fa8a380c930u, 32, 16, 4, ROW(s_cube_r)},
};

void sr_mga_button_prompts_init(void) {
    sr_button_icons_set_table(s_textures, (int)(sizeof(s_textures) / sizeof(s_textures[0])));
}
