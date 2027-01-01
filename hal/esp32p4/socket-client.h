/* Only os.c, the single client, sees these names. The worker uses
 * osnet.h directly. Buffers remain borrowed until the synchronous reply. */
#ifndef P4_SOCKET_CLIENT_H
#define P4_SOCKET_CLIENT_H
#include "mailbox.h"
uint64_t p4_call(enum p4_op op, int id, void *buf, uint32_t len);
#define osnet_listen(p,w) ((int)p4_call(P4_REQ_LISTEN,p,w,0))
#define osnet_unlisten(p) ((void)p4_call(P4_REQ_UNLISTEN,p,0,0))
#define osnet_accept(p,b,n) ((int)p4_call(P4_REQ_ACCEPT,p,b,n))
#define osnet_waiting(p) ((int)p4_call(P4_REQ_WAITING,p,0,0))
#define osnet_read(i,b,n) ((int)p4_call(P4_REQ_READ,i,b,n))
#define osnet_readable(i) ((int)p4_call(P4_REQ_READABLE,i,0,0))
#define osnet_write(i,b,n) ((int)p4_call(P4_REQ_WRITE,i,(void *)(b),n))
#define osnet_writable(i) ((int)p4_call(P4_REQ_WRITABLE,i,0,0))
#define osnet_close(i) ((void)p4_call(P4_REQ_CLOSE,i,0,0))
#define osnet_epoch_ms() p4_call(P4_REQ_EPOCH,0,0,0)
#define osnet_random(b,n) ((int)p4_call(P4_REQ_RANDOM,0,b,n))
#define osnet_trace() ((int)p4_call(P4_REQ_TRACE,0,0,0))
#endif
