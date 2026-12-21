#pragma once
#include <stdint.h>
/* The single-hart supervisor serializes admission. The registry keeps a
 * window occupied from the first disk sector until the last actor exits.
 * The three smaller regions partition the game region. */
#define OVERLAY_BASE 0x80360000u
#define OVERLAY_BYTES 0x2a0000u
#define OVERLAY_HEADER 4096u
#define OVERLAY_LIMIT (OVERLAY_BYTES-2*OVERLAY_HEADER)
static inline unsigned overlay_mask(unsigned n) {
  if (n<=0x80000u) return 2;
  if (n<=0xe0000u) return 4;
  if (n<=0x140000u) return 1;
  return n<=OVERLAY_BYTES ? 7 : 0;
}
static inline unsigned overlay_offset(unsigned mask) {
  return mask==2 ? 0x140000u : mask==4 ? 0x1c0000u : 0;
}
static inline unsigned overlay_capacity(unsigned mask) {
  return mask==1 ? 0x140000u : mask==2 ? 0x80000u : mask==4 ? 0xe0000u : mask==7 ? OVERLAY_BYTES : 0;
}
static inline int overlay_contains(const void *p) {
  return (uintptr_t)p-OVERLAY_BASE<OVERLAY_BYTES;
}
unsigned mpu_window_size(void *p);
void mpu_release_window(void *p);
