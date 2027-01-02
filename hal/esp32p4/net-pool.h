/* Private to the network core. In particular, never enter the one-hart
 * runtime's buddy allocator on this core. Small blocks hold half opens,
 * listener and connection pointer arrays. A large block holds a full TCP
 * connection. The stack reports allocation failure when either fills. */
#ifndef P4_NET_POOL_H
#define P4_NET_POOL_H
#include <stdint.h>
#include "../net/net.h"
enum { P4_SMALL = 64, P4_LARGE = 20 };
static _Alignas(16) uint8_t small[P4_SMALL][512];
static _Alignas(16) uint8_t large[P4_LARGE][(NET_TX_BUFFER + NET_RX_WINDOW + NET_CONN_HEADER + 15u) & ~15u];
static uint8_t small_used[P4_SMALL], large_used[P4_LARGE];

static void *take(uint32_t n) {
  if (n <= sizeof small[0]) {
    for (unsigned i = 0; i < P4_SMALL; ++i)
      if (!small_used[i]) { small_used[i] = 1; return small[i]; }
  } else if (n <= sizeof large[0]) {
    for (unsigned i = 0; i < P4_LARGE; ++i)
      if (!large_used[i]) { large_used[i] = 1; return large[i]; }
  }
  return 0;
}
static void give(void *p) {
  for (unsigned i = 0; i < P4_SMALL; ++i)
    if (small[i] == p) { small_used[i] = 0; return; }
  for (unsigned i = 0; i < P4_LARGE; ++i)
    if (large[i] == p) { large_used[i] = 0; return; }
}
#endif
