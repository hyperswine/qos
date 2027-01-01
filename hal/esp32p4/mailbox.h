#ifndef P4_MAILBOX_H
#define P4_MAILBOX_H
#include <stdint.h>
enum p4_op {
  P4_REQ_LISTEN, P4_REQ_UNLISTEN, P4_REQ_ACCEPT, P4_REQ_WAITING, P4_REQ_READ, P4_REQ_READABLE,
  P4_REQ_WRITE, P4_REQ_WRITABLE, P4_REQ_CLOSE, P4_REQ_EPOCH, P4_REQ_RANDOM, P4_REQ_TRACE
};
struct p4_request { enum p4_op op; int id; void *buf; uint32_t len; };
/* SPSC, exactly one outstanding request. Release publishes arguments
 * or result (including writes through buf) to the opposite side. */
struct p4_mailbox { unsigned pending; struct p4_request req; uint64_t result; };
static inline int p4_pending(struct p4_mailbox *m) {
  return __atomic_load_n(&m->pending, __ATOMIC_ACQUIRE);
}
static inline void p4_submit(struct p4_mailbox *m, struct p4_request r) {
  m->req = r;
  __atomic_store_n(&m->pending, 1, __ATOMIC_RELEASE);
}
static inline void p4_reply(struct p4_mailbox *m, uint64_t value) {
  m->result = value;
  __atomic_store_n(&m->pending, 0, __ATOMIC_RELEASE);
}
#endif
