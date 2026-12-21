/* Retain the common RV32 machine support. Direct console and timer reads
 * belong to the host kernel, which can be virt32 or Spectre-MPU. */
#define hal_putc unused_virt_putc
#define hal_mtime unused_virt_mtime
#include "hal.c"
