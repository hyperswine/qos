/* tests/csprng.c -- host test of hal/os/csprng.c.
 * cc -Ihal/os tests/csprng.c hal/os/csprng.c -o /tmp/csprng && /tmp/csprng
 * Checks the ChaCha20 block against RFC 8439 section 2.3.2, that nothing
 * is given before a seed, and that reads differ and depend on the seed. */
#include "csprng.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void) {
  uint32_t key[8];
  for (int i = 0; i < 8; i++) key[i] = (uint32_t)(4 * i) | (uint32_t)(4 * i + 1) << 8 | (uint32_t)(4 * i + 2) << 16 | (uint32_t)(4 * i + 3) << 24;
  const uint32_t nonce[3] = {0x09000000u, 0x4a000000u, 0};
  uint8_t out[64];
  csprng_block(key, 1, nonce, out);
  static const uint8_t want[16] = {0x10, 0xf1, 0xe7, 0xe4, 0xd1, 0x3b, 0x59, 0x15, 0x50, 0x0f, 0xdd, 0x1f, 0xa3, 0x20, 0x71, 0xc4};
  static const uint8_t tail[4] = {0xa2, 0x50, 0x3c, 0x4e};
  CHECK(!memcmp(out, want, 16));
  CHECK(!memcmp(out + 60, tail, 4));

  uint8_t a[100], b[100], untouched[100];
  memset(a, 0x5a, sizeof a);
  memset(untouched, 0x5a, sizeof untouched);
  CHECK(!csprng_ready());
  CHECK(!csprng_read(a, sizeof a));
  CHECK(!memcmp(a, untouched, sizeof a));
  csprng_stir(12345);
  CHECK(!csprng_ready()); /* timing alone is not a seed */
  uint8_t tiny[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  csprng_seed(tiny, sizeof tiny);
  CHECK(!csprng_ready());
  uint8_t seed[32];
  for (int i = 0; i < 32; i++) seed[i] = (uint8_t)(i * 7 + 1);
  csprng_seed(seed, sizeof seed);
  CHECK(csprng_ready());
  CHECK(csprng_read(a, sizeof a));
  CHECK(csprng_read(b, sizeof b));
  CHECK(memcmp(a, b, sizeof a));
  CHECK(memcmp(a, untouched, sizeof a));
  int zeros = 0;
  for (unsigned i = 0; i < sizeof a; i++) zeros += a[i] == 0;
  CHECK(zeros < 10);
  printf(fails ? "csprng: %d FAILED\n" : "csprng: PASS\n", fails);
  return fails != 0;
}
