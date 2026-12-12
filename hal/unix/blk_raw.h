/* Intent: Plain-C hosted block-device interface exposing a backing file
 * ($FPR_DISK, default qosp.disk) as 4 KiB pages with both synchronous helpers
 * and a bounded (64-slot) asynchronous worker queue.
 * Invariant: policy-free page store (no log/fs layout); holds an exclusive
 * nonblocking flock for process lifetime (or validates inherited
 * FPR_DISK_LOCK_FD); adjacent tail reads/flushes may coalesce. */
#ifndef QOS_BLK_RAW_H
#define QOS_BLK_RAW_H

#include <stdint.h>

#define QOS_BLK_PAGE 4096u

enum {
  QOS_BLK_READ = 0,
  QOS_BLK_WRITE = 1,
  QOS_BLK_FLUSH = 2,
  QOS_BLK_RANGE = 3,
  QOS_BLK_RECORD = 4
};

/* Idempotent setup: opens/creates backing file (sized to $FPR_DISK_MB MiB,
 * default 8) with an exclusive nonblocking flock; failure surfaces as 0 pages. */
void qos_blkraw_setup(void);
int64_t qos_blkraw_pages(void); /* capacity in 4 KiB pages; 0 = no disk */

/* Synchronous page I/O: 0 or len accepted on success, -1 on range/IO error. */
int64_t qos_blkraw_read(uint64_t page, char *dst);
int64_t qos_blkraw_write(uint64_t page, const char *src, uint64_t len);
int64_t qos_blkraw_flush(void);

/* Bounded async worker queue (64 pending slots). Each successful submission
 * owns one reference and must be paired with qos_blkraw_release(). */
void *qos_blkraw_submit(uint64_t page, const char *src, uint64_t len, int operation);
int qos_blkraw_done(void *job);
int64_t qos_blkraw_result(void *job, char *dst);
void qos_blkraw_release(void *job);

#endif /* QOS_BLK_RAW_H */
