/* csprng.c -- see csprng.h. */
#include "csprng.h"

static uint32_t key[8];
static uint32_t blocks; /* the counter within one key's life */
static int seeded;

#define ROTL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
#define QR(a, b, c, d) (a += b, d ^= a, d = ROTL(d, 16), c += d, b ^= c, b = ROTL(b, 12), a += b, d ^= a, d = ROTL(d, 8), c += d, b ^= c, b = ROTL(b, 7))

void csprng_block(const uint32_t k[8], uint32_t counter, const uint32_t nonce[3], uint8_t out[64]) {
  uint32_t s[16] = {0x61707865u, 0x3320646eu, 0x79622d32u, 0x6b206574u, k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], counter, nonce[0], nonce[1], nonce[2]};
  uint32_t x[16];
  for (int i = 0; i < 16; i++) x[i] = s[i];
  for (int i = 0; i < 10; i++) {
    QR(x[0], x[4], x[8], x[12]); QR(x[1], x[5], x[9], x[13]); QR(x[2], x[6], x[10], x[14]); QR(x[3], x[7], x[11], x[15]);
    QR(x[0], x[5], x[10], x[15]); QR(x[1], x[6], x[11], x[12]); QR(x[2], x[7], x[8], x[13]); QR(x[3], x[4], x[9], x[14]);
  }
  for (int i = 0; i < 16; i++) {
    uint32_t v = x[i] + s[i];
    out[4 * i] = (uint8_t)v; out[4 * i + 1] = (uint8_t)(v >> 8); out[4 * i + 2] = (uint8_t)(v >> 16); out[4 * i + 3] = (uint8_t)(v >> 24);
  }
}

/* The next key is the first half of a block made under the old one, so the
 * old key cannot be worked back from the new. */
static void rekey(void) {
  static const uint32_t nonce[3] = {0x79656b72u, 0, 0}; /* "rkey": never the nonce of an output block */
  uint8_t b[64];
  csprng_block(key, blocks, nonce, b);
  for (int i = 0; i < 8; i++) key[i] = b[4 * i] | (uint32_t)b[4 * i + 1] << 8 | (uint32_t)b[4 * i + 2] << 16 | (uint32_t)b[4 * i + 3] << 24;
  for (int i = 0; i < 64; i++) b[i] = 0;
  blocks = 0;
}

void csprng_seed(const uint8_t *bytes, uint32_t n) {
  /* 32 bytes at a time into the key by XOR, then through the cipher, so a
   * seed of any length is absorbed whole */
  for (uint32_t i = 0; i < n; i++) {
    key[(i % 32) / 4] ^= (uint32_t)bytes[i] << (8 * (i % 4));
    if (i % 32 == 31 || i + 1 == n) rekey();
  }
  if (n >= 16) seeded = 1; /* fewer bytes than this is not a seed worth trusting */
}

void csprng_stir(uint32_t sample) {
  key[blocks & 7] ^= sample;
  blocks++; /* which word a sample lands in moves on; the next read rekeys */
}

int csprng_ready(void) { return seeded; }

int csprng_read(uint8_t *out, uint32_t n) {
  static const uint32_t nonce[3] = {0, 0, 0};
  if (!seeded) return 0;
  rekey(); /* absorbs any stirred samples */
  uint8_t b[64];
  for (uint32_t i = 0; i < n; i += 64) {
    csprng_block(key, ++blocks, nonce, b);
    for (uint32_t k = 0; k < 64 && i + k < n; k++) out[i + k] = b[k];
  }
  for (int i = 0; i < 64; i++) b[i] = 0;
  rekey(); /* what was given out cannot be recomputed from what is kept */
  return 1;
}
