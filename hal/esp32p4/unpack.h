/* unpack.h -- expand one raw LZ4 block.
 *
 * Intent: the flash-boot loader (flash.c) keeps the kernel compressed so a
 * whole server such as Logbook (2.0 MiB) fits the 1.8 MiB application
 * slot; tools/p4-layout.c packs it and runs this same code over the result
 * before anything is written to a board.
 *
 * Owns: the format's reading. Every length and offset is treated as
 * hostile: nothing is read outside p[0..n) or written outside
 * out[0..cap), and a match may only reach back into bytes already
 * written. Returns the bytes written, or 0 for a block that is malformed
 * or does not fit (an empty block is malformed here: there is no empty
 * kernel).
 *
 * Bounds: cap and n are the caller's; lengths are 32-bit and checked
 * against what is left before use, so no sum can wrap.
 */
#ifndef P4_UNPACK_H
#define P4_UNPACK_H
#include <stdint.h>

/* the rest of a length whose four-bit field was full: bytes of 255 and a last one below */
static int unpack_length(const uint8_t **p, const uint8_t *end, uint32_t *len, uint32_t most) {
  if (*len != 15) return 1;
  for (;;) {
    if (*p == end) return 0;
    uint32_t next = *(*p)++;
    if (next > most - *len) return 0;
    *len += next;
    if (next != 255) return 1;
  }
}

static uint32_t unpack(volatile uint8_t *out, uint32_t cap, const uint8_t *p, uint32_t n) {
  const uint8_t *end = p + n;
  uint32_t used = 0;
  while (p < end) {
    uint32_t token = *p++, lit = token >> 4, match = token & 15;
    if (!unpack_length(&p, end, &lit, cap) || lit > (uint32_t)(end - p) || lit > cap - used) return 0;
    for (uint32_t i = 0; i < lit; i++) out[used + i] = p[i];
    p += lit; used += lit;
    if (p == end) return used; /* the last sequence is literals only */
    if (end - p < 2) return 0;
    uint32_t back = p[0] + 256u * p[1];
    p += 2;
    if (!back || back > used || !unpack_length(&p, end, &match, cap) || match > cap - used || 4 > cap - used - match) return 0;
    match += 4;
    /* byte by byte and forwards: a match may overlap what it writes */
    for (uint32_t i = 0; i < match; i++) out[used + i] = out[used + i - back];
    used += match;
  }
  return 0; /* ended inside a sequence */
}
#endif
