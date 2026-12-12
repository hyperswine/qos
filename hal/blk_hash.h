/* Intent: Header-only QLog 31-polynomial chunk hash mod 1e9+7 in pure C
 * (shared by hal/blk_pack.h and tests/host/blkhash_check.c, matching
 * programs/mods/qlog.fpr and mkdisk.sol).
 * Invariant: uses 64-bit modulo on 64-bit targets and a split 32-bit fold
 * (avoiding __umoddi3) on 32-bit targets; both produce identical uint32_t
 * results in [0, 1e9+7). */
#ifndef QOS_BLK_HASH_H
#define QOS_BLK_HASH_H
#include <stdint.h>

#define BLK_HASH_P     1000000007u
#define BLK_HASH_SPLIT (BLK_HASH_P / 31u) /* 32258064 */

static inline uint32_t blk_hash_byte32(uint32_t acc, uint8_t b);
static inline uint64_t blk_hash_byte64(uint64_t acc, uint8_t b);

/* fold n bytes into acc0 (any value: reduced mod p once, as the 64-bit form
 * would have on its first step) */
static inline uint32_t blk_hash_bytes(uint64_t acc0, const uint8_t *p, uintptr_t n) {
#if UINTPTR_MAX > 0xffffffffu
  uint64_t acc = acc0 % BLK_HASH_P;
  for (uintptr_t i = 0; i < n; i++) acc = blk_hash_byte64(acc, p[i]);
  return (uint32_t)acc;
#else
  uint32_t acc = (uint32_t)(acc0 % BLK_HASH_P);
  for (uintptr_t i = 0; i < n; i++) acc = blk_hash_byte32(acc, p[i]);
  return acc;
#endif
}

/* ---- Helpers ---- */

/* acc must be in [0, p): blk_hash_bytes's own results always are */
static inline uint32_t blk_hash_byte32(uint32_t acc, uint8_t b) {
  uint32_t q = acc / BLK_HASH_SPLIT; /* 0..31 */
  /* (acc - q*split)*31 + b - q*23 == acc*31 + b - q*p exactly, and its true
   * value lies in [-713, p + 255], inside int32: so it is computed in uint32
   * (defined modulo 2^32, where both sides agree) and read back as int32 */
  int32_t raw = (int32_t)(acc * 31u + b - q * BLK_HASH_P);
  if (raw < 0) raw += (int32_t)BLK_HASH_P;
  else if ((uint32_t)raw >= BLK_HASH_P) raw -= (int32_t)BLK_HASH_P;
  return (uint32_t)raw;
}

static inline uint64_t blk_hash_byte64(uint64_t acc, uint8_t b) {
  return (acc * 31u + b) % BLK_HASH_P;
}
#endif
