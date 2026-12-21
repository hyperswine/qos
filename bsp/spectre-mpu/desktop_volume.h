#pragma once
#include "board.h"

/* Development volume only. The scanout engines read exactly 600 KiB
 * per page. Leave 704 KiB for those pixels, alignment and GPU descriptors.
 * Two 320 KiB tails plus 1408 KiB below the first page hold a 2 MiB QLog.
 * Both the stage and the block backend translate the same byte offsets. */
#define DESKTOP_TAIL 0xb0000u
#define DESKTOP_SPAN (0x100000u - DESKTOP_TAIL)
#define DESKTOP_HEAD (0x200000u - 2u * DESKTOP_SPAN)
#define DESKTOP_BASE (MPU_SCAN_BASE - 0x100000u - DESKTOP_HEAD)

static inline uintptr_t desktop_address(unsigned offset) {
  if (offset < DESKTOP_HEAD)
    return DESKTOP_BASE + offset;
  offset -= DESKTOP_HEAD;
  if (offset < DESKTOP_SPAN)
    return MPU_SCAN_BASE - DESKTOP_SPAN + offset;
  return MPU_SCAN_BASE + DESKTOP_TAIL + (offset - DESKTOP_SPAN);
}
