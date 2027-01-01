#pragma once
#include <stdint.h>
enum { P4_READ, P4_WRITE, P4_ERASE, P4_SECTOR = 4096, P4_CAPACITY = 1 << 20 };
typedef int (*p4_io)(unsigned op, uint32_t address, void *data, uint32_t bytes);
void p4_bind(p4_io service);
int p4_mount(void);
int p4_save(void);
/* Save changes nobody synced once they have waited P4_WRITEBACK_MS
 * (hal/os/ramfs.c). Call it often with a steady millisecond clock. */
int p4_writeback(uint32_t now_ms);
