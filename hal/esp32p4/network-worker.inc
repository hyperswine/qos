#include "mailbox.h"
static struct p4_mailbox mailbox;

uint64_t p4_call(enum p4_op op, int id, void *buf, uint32_t len) {
  p4_submit(&mailbox, (struct p4_request){op, id, buf, len});
  /* No cancellation: returning a borrowed buffer while the worker still
   * owns it would corrupt the application. Fail closed on a stalled peer:
   * 30 s with no answer from a worker that is not reconnecting. A
   * reconnect is bounded by wifi_start's own timeouts, so the wait for
   * one is not counted; without this a Wi-Fi outage stopped the board. */
  enum { STALL_US = 30000000 };
  uint64_t deadline = p4_now_us() + STALL_US;
  while (p4_pending(&mailbox)) {
    for (unsigned i = 0; i < 256; i++) if (!p4_pending(&mailbox)) return mailbox.result;
    if (__atomic_load_n(&reconnecting, __ATOMIC_ACQUIRE)) deadline = p4_now_us() + STALL_US;
    if (p4_now_us() >= deadline) {
      say("P4 STOP: network worker timeout\n");
      for (;;) __asm__ volatile("wfi");
    }
  }
  return mailbox.result;
}

static uint64_t serve_request(struct p4_request r) {
  switch (r.op) {
    case P4_REQ_LISTEN: return osnet_listen(r.id, r.buf);
    case P4_REQ_UNLISTEN: osnet_unlisten(r.id); return 0;
    case P4_REQ_ACCEPT: return osnet_accept(r.id, r.buf, r.len);
    case P4_REQ_WAITING: return osnet_waiting(r.id);
    case P4_REQ_READ: return osnet_read(r.id, r.buf, r.len);
    case P4_REQ_READABLE: return osnet_readable(r.id);
    case P4_REQ_WRITE: return osnet_write(r.id, r.buf, r.len);
    case P4_REQ_WRITABLE: return osnet_writable(r.id);
    case P4_REQ_CLOSE: osnet_close(r.id); return 0;
    case P4_REQ_EPOCH: return osnet_epoch_ms();
    case P4_REQ_RANDOM: return osnet_random(r.buf, r.len);
    case P4_REQ_TRACE: return osnet_trace();
  }
  return -1;
}

/* Bound both sides so neither a busy watcher nor input can starve its
 * peer: at most 8 requests a turn. The client sends its next request
 * only after it has read this reply, so after a reply wait a little
 * for it (FOLLOW_ON looks, well under a link turn); without the wait
 * the loop saw the mailbox empty every time and a watcher pass of N
 * descriptors cost N link turns. Not measured on the board. */
static void serve_pending(void) {
  enum { BATCH = 8, FOLLOW_ON = 256 };
  for (unsigned served = 0; served < BATCH; served++) {
    for (unsigned look = served ? FOLLOW_ON : 1; look && !p4_pending(&mailbox); look--) {}
    if (!p4_pending(&mailbox)) break;
    p4_reply(&mailbox, serve_request(mailbox.req));
  }
}

/* A reconnect waits on the C6 for seconds at a time (board.c and wifi.c
 * call this from those waits). The worker is alive through them, so it
 * says so to the LP monitor, and once the stack has been started it keeps
 * answering the scheduler core: without this every actor stopped for the
 * length of a Wi-Fi outage, whether or not it used the network. Only the
 * worker, and only inside join(): other waits on either core are not its
 * business, and the monitor's self-test stalls this core with one. */
void p4_waiting(void) {
  uint32_t hart;
  __asm__ volatile("csrr %0, mhartid" : "=r"(hart));
  if (hart != 1 || !__atomic_load_n(&reconnecting, __ATOMIC_RELAXED)) return;
#ifdef P4_MANAGER
  lp_beat(1);
#endif
  if (net_started) serve_pending();
}

static void worker_loop(void) {
#ifdef P4_MANAGER_TEST
  lp_peer_test();
#endif
  join();
  for (;;) {
#ifdef P4_MANAGER
    lp_beat(1);
#endif
    serve_pending();
    service_reconnect();
    service_link();
  }
}
