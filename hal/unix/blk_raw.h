/* Intent: Plain-C hosted block-device interface exposing a backing file
 * ($FPR_DISK, default qosp.disk) as 4 KiB pages with both synchronous helpers
 * and a bounded (64-slot) asynchronous worker queue.
 * Invariant: policy-free page store (no log/fs layout); holds an exclusive
 * nonblocking flock for process lifetime (or validates inherited
 * FPR_DISK_LOCK_FD); adjacent tail reads/flushes may coalesce. */

/* blk_raw.h -- the hosted disk tier: one host FILE as an array of
 * 4 KiB pages.  hal/virt/blk.c's contract verbatim: the disk is pages,
 * read and written whole, policy-free -- no log, no records, no index,
 * no files.  Every one of those is POLICY and lives in FPRISC
 * (mods/qlog.fpr, diskfs.fpr); this tier will happily read or
 * overwrite any page, and that the filesystem above only ever APPENDS
 * is the filesystem's discipline, not the driver's.
 *
 * Raw-core discipline (net_raw/gfx_raw/evdev_raw): plain C, no V
 * values, one implementation callable from a HAL table entry (qosp)
 * or any future dispatch alike. */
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

/* Open the backing file, creating it if absent: $FPR_DISK names the
 * path (default "qosp.disk" in the working directory); a fresh file
 * is created zero-filled at $FPR_DISK_MB MiB (default 8 -- the same
 * size native-run seeds disk.img at).  A zero page 0 is simply an
 * unformatted superblock, which qlog.fpr's `ensure` formats on first
 * touch: creation is the HAL's job, formatting is the filesystem's,
 * the same split a blank virtio disk has on virt.
 * The descriptor holds an exclusive nonblocking flock for its lifetime,
 * shared with the offline installer. FPR_DISK_LOCK_FD optionally supplies
 * the CLI's inherited locked description; it must match FPR_DISK's inode.
 * Idempotent; failure is not fatal here -- it surfaces as 0 pages,
 * the honest no-disk state system.fpr already degrades on. */
void qos_blkraw_setup(void);
int64_t qos_blkraw_pages(void); /* capacity in 4 KiB pages; 0 = no disk */

/* Synchronous page I/O: 0 or len accepted on success, -1 on range/IO error. */

/* read page -> exactly QOS_BLK_PAGE bytes into dst; 0, or -1 when the
 * page is out of range / no disk / IO error */
int64_t qos_blkraw_read(uint64_t page, char *dst);
/* write src (len <= QOS_BLK_PAGE, zero-padded to a whole page) to
 * page; returns len accepted, or -1 out of range / oversize / error */
int64_t qos_blkraw_write(uint64_t page, const char *src, uint64_t len);
/* Flush data/file metadata and the backing file's directory entry.  This
 * synchronous mechanism returns 0 on success, -1 on an unavailable disk or
 * any host sync error.  Actor callers submit QOS_BLK_FLUSH instead. */
int64_t qos_blkraw_flush(void);

/* Bounded async worker queue (64 pending slots). Each successful submission
 * owns one reference and must be paired with qos_blkraw_release(). */

/* Each successful submission owns one reference and consumes one of 64
 * admission slots until completion, even if its caller releases it early.
 * Adjacent matching reads or flushes at the FIFO tail can return the same
 * handle. Release once per successful submission. The worker owns its data,
 * so each read caller can copy the result to its own destination before release.
 * A FLUSH (page=0, src=NULL, len=0) observes all preceding writes. It returns
 * 0 on host sync success or -1 on failure, and ignores the result destination. */
void *qos_blkraw_submit(uint64_t page, const char *src, uint64_t len, int operation);
int qos_blkraw_done(void *job);
int64_t qos_blkraw_result(void *job, char *dst);
void qos_blkraw_release(void *job);

#endif /* QOS_BLK_RAW_H */
