/* Shared virt32 and Spectre-MPU qualification fixture. The RAM stage's
 * W transfer ends at 0x80800000. Four little endian length bytes and
 * 24 reserved bytes precede the unchanged SDK package. */
#include "fpr.h"
static V archive(V unused) {
  (void)unused;
  uint32_t *start = (uint32_t *)0x80600000u;
  uint32_t n = start[0];
  if (!n || n > 2097152u-28 || fpr_current_pid()) fpr_actor_fail("invalid fixture");
  _Static_assert(__builtin_offsetof(str_t, bytes) == 12, "expected RV32 string layout");
  str_t *s = (str_t *)((uint8_t *)start+16);
  s->tid = T_STR;
  s->var = 0;
  s->len = n;
  return (V)s;
}
FPR_FN(fpr_g_Sys_x2empuArchive, archive, 1);
#ifndef SPECTRE_MPU
#include "../bsp/spectre-mpu/metrics.c"
#endif
