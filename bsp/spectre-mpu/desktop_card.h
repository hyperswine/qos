#pragma once
#include <stdint.h>

/* Candidate on the surveyed development card only. Require a separate
 * opt-in before provisioning. Matching geometry is not ownership. */
#define DESKTOP_HEADER 0x07360000u
#define DESKTOP_BLOCK (DESKTOP_HEADER + 8u)
#define DESKTOP_BLOCKS 16384u
#define DESKTOP_END (DESKTOP_BLOCK + DESKTOP_BLOCKS)
#define DESKTOP_LAST 0x0747e7ffu
_Static_assert(DESKTOP_HEADER >= 0x07358000u && DESKTOP_END <= DESKTOP_LAST,
               "desktop storage outside the unpartitioned tail");

static inline unsigned card_le16(const uint8_t *p) {
  return p[0] | (unsigned)p[1] << 8;
}
static inline unsigned card_le32(const uint8_t *p) {
  return card_le16(p) | card_le16(p+2) << 16;
}
static int desktop_layout(const uint8_t *mbr, unsigned last) {
  if (last!=DESKTOP_LAST || card_le16(mbr+510)!=0xaa55) return 0;
  const uint8_t *p=mbr+446;
  if ((p[0]&127) || p[4]!=0x83 || card_le32(p+8)!=0x2000 || card_le32(p+12)!=0x734e000) return 0;
  p+=16;
  if ((p[0]&127) || p[4]!=6 || card_le32(p+8)!=0x7350000 || card_le32(p+12)!=0x8000) return 0;
  for (unsigned i=16;i<48;i++) if (p[i]) return 0;
  return 1;
}

/* Map logical sectors only after a verified mount. The header is outside
 * the block device. Check before adding the base to prevent wrapping. */
static inline int desktop_sector(uint32_t logical, uint32_t *physical) {
  if (logical>=DESKTOP_BLOCKS) return 0;
  *physical=DESKTOP_BLOCK+logical;
  return 1;
}

/* Preflight for this specific erased range. Refuse zeroes, even a single
 * changed word, and unreadable sectors. Never infer permission to write. */
static inline int desktop_erased(unsigned last,
    int (*read_sector)(uint32_t,volatile uint32_t *)) {
  uint32_t data[128];
  if (last!=DESKTOP_LAST || !read_sector(0,data) ||
      !desktop_layout((const uint8_t *)data,last)) return 0;
  for (unsigned lba=DESKTOP_HEADER;lba<DESKTOP_END;lba++) {
    if (!read_sector(lba,data)) return 0;
    for (unsigned i=0;i<128;i++) if (data[i]!=UINT32_MAX) return 0;
  }
  return 1;
}
