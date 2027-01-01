#include "mailbox.h"
static struct p4_mailbox mailbox;

uint64_t p4_call(enum p4_op op, int id, void *buf, uint32_t len) {
  p4_submit(&mailbox, (struct p4_request){op, id, buf, len});
  /* No cancellation: returning a borrowed buffer while the worker still
   * owns it would corrupt the application. Fail closed on a stalled peer. */
  uint64_t deadline = p4_now_us() + 30000000;
  while (p4_pending(&mailbox)) {
    for (unsigned i = 0; i < 256; i++) if (!p4_pending(&mailbox)) return mailbox.result;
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

static void worker_loop(void) {
#ifdef P4_MANAGER_TEST
  lp_peer_test();
#endif
  join();
  for (;;) {
#ifdef P4_MANAGER
    lp_beat(1);
#endif
    /* Bound both sides so neither a busy watcher nor input can starve its peer. */
    for (unsigned i = 0; i < 8 && p4_pending(&mailbox); i++)
      p4_reply(&mailbox, serve_request(mailbox.req));
    service_reconnect();
    service_link();
  }
}
