#include "fpr.h"
#include "game_volume.h"
/* The stage writes length at offset 0, QAR2 bytes at offset 4092.
 * The borrowed string is valid only through placement. */
static V archive(V id) {
  uintptr_t start = UNTAG(id) ? GAME_BASE : SHELL_BASE;
  uint32_t size = UNTAG(id) ? GAME_BYTES : SHELL_BYTES;
  uint32_t n = *(uint32_t *)start;
  if (fpr_current_pid() || n < 7 || n > size - 4092)
    fpr_actor_fail("invalid resident archive");
  _Static_assert(__builtin_offsetof(str_t,bytes) == 12, "expected RV32 strings");
  str_t *s = (str_t *)(start + 4080);
  s->tid = T_STR;
  s->var = 0;
  s->len = n;
  return (V)s;
}
FPR_FN(fpr_g_Sys_x2empuArchive, archive, 1);
