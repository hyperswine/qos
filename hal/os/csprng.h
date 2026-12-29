/* csprng.h -- random bytes for a board with no entropy source of its own.
 *
 * Intent: programs written for a hosted machine read /dev/urandom for
 * session tokens and salts. A soft core has no noise source, so the
 * entropy has to come from outside: whoever carries the board's network
 * hands it seed bytes (hal/link/qlink_sock.c takes 32 from the host's own
 * generator at each session). Until a seed has arrived there is nothing
 * random to give, and csprng_read says so instead of inventing bytes.
 *
 * Owns: the generator's state. ChaCha20 (RFC 8439) keyed by the pool, with
 * the key replaced from its own output after every read, so a later leak
 * of the state does not reveal bytes already given out.
 *
 * Trust: the output is as secret as the seed's path. Over a UART cable on
 * a desk that is the tester's own machine; it is not a claim about a board
 * in someone else's hands.
 */
#ifndef QOS_CSPRNG_H
#define QOS_CSPRNG_H
#include <stdint.h>

/* Mix n bytes into the pool. Seed bytes count as entropy; timing samples
 * (csprng_stir) only make the state harder to guess and never by
 * themselves make the generator ready. */
void csprng_seed(const uint8_t *bytes, uint32_t n);
void csprng_stir(uint32_t sample);
/* 1 once a seed has arrived */
int csprng_ready(void);
/* n random bytes into out: 1, or 0 with out untouched when no seed has arrived */
int csprng_read(uint8_t *out, uint32_t n);
/* one ChaCha20 block, exposed for the test against RFC 8439's vector */
void csprng_block(const uint32_t key[8], uint32_t counter, const uint32_t nonce[3], uint8_t out[64]);
#endif
