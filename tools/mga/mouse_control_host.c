#include "mouse_control.h"

#include "graphics_config.h"
#include "recomp.h"
#include "ui_layout.h"
#include "widescreen.h"

#include <math.h>

static int guest_read(void *context, uint32_t address, void *out, uint32_t size) {
    uint8_t *bytes = (uint8_t *)out;
    (void)context;
    if (!sr_inrange(address) || !sr_inrange(address + size - 1u)) return 0;
    for (uint32_t i = 0; i < size; i++) bytes[i] = sr_r8(address + i);
    return 1;
}

/* Inverse of the transform the renderers apply to a HUD widget (ui_layout.toml). */
static void hud_map(
    void *context, const SrPointerState *pointer, const char *widget, const float box[4],
    float *x, float *y) {
    const char *stage = sr_ui_layout_stage();
    float scale = sr_graphics_effective_ui_scale();
    int mode = sr_graphics_effective_ui_scale_mode();
    float aspect = SR_WS_NATIVE_ASPECT;
    uint32_t width = pointer->frame_w, height = pointer->frame_h;
    SrUiClassification region;
    SrUiTransform transform;
    int active;
    (void)context;
    if (!stage || !stage[0]) stage = sr_widescreen_current_stage();
    active = sr_widescreen_resolve_stage_aspect(
        sr_graphics_effective_aspect(), stage, 0u, 0u, NULL, &aspect);
    if (!sr_ui_layout_split_active(active, scale, mode)) return;
    if (!width || !height) {
        height = 272u;
        width = (uint32_t)lroundf(272.0f * aspect);
    }
    sr_ui_layout_classify(
        stage, 0u, sr_ui_widget_named(widget), "", 1, 6, 0u, box[0], box[1], box[2], box[3], &region);
    sr_ui_layout_compute_transform(&region, width, height, scale, mode, &transform);
    *x = (pointer->u * (float)width - transform.offset_x) / transform.scale_x;
    *y = (pointer->v * (float)height - transform.offset_y) / transform.scale_y;
}

static uint32_t handle_pointer(const SrPointerState *pointer, uint32_t buttons) {
    static const MgaMouseHost host = {guest_read, hud_map, NULL};
    static MgaMouse mouse;
    return mga_mouse_sample(&mouse, &host, pointer, buttons);
}

void sr_mga_mouse_install(void) {
    sr_pointer_set_handler(handle_pointer);
}
