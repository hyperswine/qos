/* Exercise the same SPSC handoff and private pool as the RAM worker. */
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include "../hal/esp32p4/mailbox.h"
#include "../hal/esp32p4/net-pool.h"

static struct p4_mailbox box;
enum { ROUNDS = 50000 };
static void *worker(void *unused) {
  (void)unused;
  for (unsigned i = 0; i < ROUNDS; i++) {
    while (!p4_pending(&box)) {}
    struct p4_request r = box.req;
    assert(r.op == P4_REQ_READ && r.id == (int)i && r.len == sizeof(unsigned));
    unsigned *buf = r.buf;
    assert(*buf == i);
    *buf = ~i;
    p4_reply(&box, ((uint64_t)i << 32) | ~i);
  }
  return NULL;
}

int main(void) {
  void *headers[P4_SMALL], *full[P4_LARGE];
  for (unsigned i = 0; i < P4_SMALL; i++) assert((headers[i] = take(128)));
  assert(!take(128));
  for (unsigned i = 0; i < P4_LARGE; i++)
    assert((full[i] = take(NET_TX_BUFFER + NET_RX_WINDOW + 120)));
  assert(!take(4096) && !take(sizeof large[0] + 1));
  give(headers[1]);
  give(full[2]);
  assert(take(32) == headers[1] && take(4096) == full[2]);
  pthread_t other;
  assert(!pthread_create(&other, NULL, worker, NULL));
  for (unsigned i = 0; i < ROUNDS; i++) {
    unsigned buf = i;
    p4_submit(&box, (struct p4_request){P4_REQ_READ, (int)i, &buf, sizeof buf});
    while (p4_pending(&box)) {}
    assert(buf == ~i && box.result == (((uint64_t)i << 32) | ~i));
  }
  assert(!pthread_join(other, NULL));
  puts("p4-worker: PASS");
}
