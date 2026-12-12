/* Intent: Freestanding SHA-256 implementation shared by qosp host, native
 * loader, and appside entry. Exports `qosp_sha256` and `qosp_sha256_pair`
 * (hashes two disjoint spans without concatenation). Uses compiler builtins
 * instead of <string.h> so freestanding apps can link it directly. */

/* sha256.c -- SHA-256, the host's one piece of arithmetic.  Whether a digest
 * is ACCEPTABLE is decided by whoever asked: qosp.fpr for the app's image,
 * host.c's plugin loader for a plugin's.  (Moved out of qa.c, the C archive
 * parser, when that was deleted: ../fprisc/docs/2026-09-19-C-REDUCTION.md.) */

#include <stdint.h>
#include <stddef.h>  /* freestanding: linked into apps too (appside/entry.c), so builtins, not <string.h> */

typedef struct {
  uint32_t h[8];
  uint64_t bytes;
  size_t used;
  unsigned char block[64];
} sha_ctx;

static void sha_block(uint32_t h[8], const unsigned char *p);
static void sha_feed(sha_ctx *c, const unsigned char *p, uint64_t n);

/* Hash disjoint spans as one byte sequence without concatenation storage.
 * Native loading checks RELOC || IMPORT before requesting any image block. */
void qosp_sha256_pair(const unsigned char *a, uint64_t an,
                      const unsigned char *b, uint64_t bn, unsigned char out[32]) {
  sha_ctx c = {{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19}, 0, 0, {0}};
  sha_feed(&c, a, an);
  sha_feed(&c, b, bn);
  c.block[c.used++] = 0x80;
  if (c.used > 56) {
    __builtin_memset(c.block + c.used, 0, 64 - c.used);
    sha_block(c.h, c.block);
    c.used = 0;
  }
  __builtin_memset(c.block + c.used, 0, 56 - c.used);
  uint64_t bits = c.bytes * 8;
  for (int k = 0; k < 8; k++) c.block[63 - k] = (unsigned char)(bits >> (8 * k));
  sha_block(c.h, c.block);
  for (int k = 0; k < 8; k++) {
    out[4*k]   = (unsigned char)(c.h[k] >> 24);
    out[4*k+1] = (unsigned char)(c.h[k] >> 16);
    out[4*k+2] = (unsigned char)(c.h[k] >> 8);
    out[4*k+3] = (unsigned char)(c.h[k]);
  }
}

void qosp_sha256(const unsigned char *msg, uint64_t n, unsigned char out[32]) {
  qosp_sha256_pair(msg, n, 0, 0, out);
}

/* ---- Helpers ---- */

static const uint32_t sha_k[64] = {
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
  0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
  0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
  0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
  0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
  0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};

#define ROR(x,n) (((x)>>(n))|((x)<<(32-(n))))

static void sha_block(uint32_t h[8], const unsigned char *p) {
  uint32_t w[64], a,b,c,d,e,f,g,hh;
  for (int i = 0; i < 16; i++)
    w[i] = (uint32_t)p[4*i]<<24 | (uint32_t)p[4*i+1]<<16 | (uint32_t)p[4*i+2]<<8 | p[4*i+3];
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = ROR(w[i-15],7) ^ ROR(w[i-15],18) ^ (w[i-15]>>3);
    uint32_t s1 = ROR(w[i-2],17) ^ ROR(w[i-2],19) ^ (w[i-2]>>10);
    w[i] = w[i-16] + s0 + w[i-7] + s1;
  }
  a=h[0]; b=h[1]; c=h[2]; d=h[3]; e=h[4]; f=h[5]; g=h[6]; hh=h[7];
  for (int i = 0; i < 64; i++) {
    uint32_t s1 = ROR(e,6) ^ ROR(e,11) ^ ROR(e,25);
    uint32_t ch = (e & f) ^ (~e & g);
    uint32_t t1 = hh + s1 + ch + sha_k[i] + w[i];
    uint32_t s0 = ROR(a,2) ^ ROR(a,13) ^ ROR(a,22);
    uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t t2 = s0 + mj;
    hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
  }
  h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
}

static void sha_feed(sha_ctx *c, const unsigned char *p, uint64_t n) {
  c->bytes += n;
  while (n) {
    if (!c->used && n >= 64) {
      sha_block(c->h, p); p += 64; n -= 64;
    } else {
      size_t take = n < 64 - c->used ? (size_t)n : 64 - c->used;
      __builtin_memcpy(c->block + c->used, p, take);
      c->used += take; p += take; n -= take;
      if (c->used == 64) { sha_block(c->h, c->block); c->used = 0; }
    }
  }
}
