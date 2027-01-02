#pragma once
#include "store.h"

/* One caller at a time under the kernel lock. A late resume leaves the
 * peer's state unknown. Refuse further flash operations until reboot. */
static int resume_failed;
static int wait_stall(unsigned mask, int wanted) {
  for (unsigned i = 0; i < 100000; ++i)
    if (!!(REG(STALLED) & mask) == wanted) return 1;
  return 0;
}
static int guarded_io(unsigned hart, p4_io service, unsigned op, uint32_t at,
                      void *buf, uint32_t n) {
  if (resume_failed) return -1;
  unsigned shift = hart ? 24 : 16;
  unsigned mask = hart ? BIT(0) : BIT(1);
  REG(STALL) = (REG(STALL) & ~(0xffu << shift)) | (0x86u << shift);
  stall_fence();
  int rc = -1;
  if (wait_stall(mask, 1)) {
    rc = service(op, at, buf, n);
#ifdef P4_MANAGER
    lp_beat(0);
    lp_beat(1);
#endif
  }
  REG(STALL) |= 0xffu << shift;
  stall_fence();
  if (!wait_stall(mask, 0)) {
    resume_failed = 1;
    return -1;
  }
  return rc;
}
