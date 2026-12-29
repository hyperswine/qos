/* ramfs.h -- a file tree held in memory, for boards whose programs use the
 * hosted file primitives (Os.open, Os.readFile, ...) and have no disk that C
 * can reach.
 *
 * Intent:
 *   QOS's own storage (QLog on the SD card) is an FP-RISC service reached by
 *   messages. A server program written for a hosted machine calls Os.* from
 *   wherever it is, and expects POSIX behaviour: a file is bytes under a
 *   path, a directory lists its names, rename replaces. This gives exactly
 *   that and nothing durable: power off and it is gone. hal/os/os.c binds
 *   it to the primitives.
 *
 * Paths: "/" separates; a leading "/" or "./" and repeated or trailing "/"
 * do not matter; "" is the root, which always exists. ".." is refused.
 * Every call returns 0 or a positive count on success and a negative RF_E*
 * otherwise; rf_error names it in the words strerror uses, because programs
 * show them and some compare them.
 *
 * Limits: memory. Each file is one block that doubles as it grows; a call
 * that cannot get memory fails with RF_ENOMEM and changes nothing.
 * One thread: no locking. */
#ifndef QOS_RAMFS_H
#define QOS_RAMFS_H
#include <stdint.h>

enum { RF_ENOENT = -1, RF_EEXIST = -2, RF_ENOTDIR = -3, RF_EISDIR = -4, RF_ENOTEMPTY = -5,
       RF_EBADF = -6, RF_ENOMEM = -7, RF_EINVAL = -8, RF_EACCES = -9, RF_EIO = -10, RF_ENOSPC = -11 };
enum { RF_FILE = 0, RF_DIR = 1 };

const char *rf_error(int code);
/* the clock that stamps changes, in seconds; NULL stamps 0 */
void rf_clock(uint32_t (*seconds)(void));

int rf_stat(const char *path, int *kind, uint32_t *size, uint32_t *mtime);
int rf_mkdir(const char *path);                 /* an existing directory is success */
int rf_remove(const char *path);                /* a file, or an empty directory */
int rf_rename(const char *from, const char *to);/* replaces a file; moves a directory with all under it */
/* The names directly inside a directory, sorted by byte value. */
int rf_list(const char *path, void (*each)(void *ctx, const char *name, uint32_t len), void *ctx);

/* mode: "r" read; "w" create and empty; "a" create, every write at the end;
 * "rw" create, read and write; "x" create, fail if present. A handle >= 0. */
int rf_open(const char *path, const char *mode);
int rf_read(int handle, void *into, uint32_t max);       /* 0 at the end */
int rf_write(int handle, const void *from, uint32_t n);  /* n, or nothing written */
int rf_seek(int handle, uint32_t at);                    /* the new position */
int rf_size(int handle, uint32_t *size);
#ifdef P4_PERSIST
int rf_checkpoint(int handle);
#endif
int rf_close(int handle);
#endif
