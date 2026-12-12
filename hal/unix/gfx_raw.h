/* Intent: Plain-C GPU rendering and input-polling interface (hal/unix/gfx.c)
 * shared by the co-compiled POSIX GFX HAL and QOS Portable (haltab.c).
 * Invariant: gfx_render_scene/overlay inspect FP-RISC scene values read-only
 * and allocation-free across the shared address space; context ownership is
 * serialized by one graphics actor. */
#ifndef QOS_GFX_RAW_H
#define QOS_GFX_RAW_H

#include <stdint.h>

void gfx_init(int w, int h); /* w==0||h==0 auto-sizes to display */
void gfx_dims(int *w, int *h);
int gfx_render_scene(uint64_t scenev, int64_t *draws, int64_t *dyn_bytes);
int gfx_render_overlay(uint64_t scenev, uint64_t ui, int64_t dist, int64_t *draws, int64_t *dyn_bytes);
int gfx_save_ppm(const char *path); /* 0 ok, 1 io failure */
int64_t gfx_mesh_load(const char *name, const char *text, uint64_t len); /* triangles, -1 bad */
int gfx_input_poll(int64_t *kind, int64_t *a, int64_t *c); /* 1 = event */

#endif
