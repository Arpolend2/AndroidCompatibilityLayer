#ifndef SHARED_MICROG_WORKER_H
#define SHARED_MICROG_WORKER_H

#include "../core/include/megler.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int shared_microg_worker_main(int argc, char **argv, const megler_gfx_host *graphics);
bool MEGLER_CB shared_microg_gpu_present_pixels(void *user, const void *pixels, int width, int height, int stride);
bool shared_microg_gpu_frame_owner(uint64_t *channel, uint64_t *generation);
uint64_t shared_microg_surface_epoch(void);
bool shared_microg_send_scene(const void *data, size_t size, uint64_t channel, uint64_t generation,
                             uint64_t surface_epoch);
void shared_microg_fail_scene(void);

/* The headless CPU worker has no Qt Quick scene consumer; forward bitmap frames instead. */
static inline void shared_microg_worker_disable_native_scene(megler_gfx_host *graphics)
{
    if (!graphics) return;
    graphics->canvas_new_scene = NULL;
    graphics->begin_scene_frame = NULL;
    graphics->present_scene_frame = NULL;
    graphics->scene_operation_identity = NULL;
    graphics->draw_native_control = NULL;
    graphics->try_draw_native_control = NULL;
    graphics->begin_native_control_fallback = NULL;
    graphics->end_native_control_fallback = NULL;
}

#ifdef __cplusplus
}
#endif

#endif
