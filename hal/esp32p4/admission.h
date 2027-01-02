#pragma once
#include <stdint.h>

/* Reserve headroom for each queued or active render and the proposed one.
 * Divide first so no connection count or KiB product can wrap on RV32. */
static inline int p4_can_render(uint32_t free_kib, uint32_t floor_kib,
                                uint32_t render_kib, uint32_t outstanding) {
  return free_kib >= floor_kib &&
    (!render_kib || outstanding < (free_kib - floor_kib) / render_kib);
}
