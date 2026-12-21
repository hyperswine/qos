/* Read-only probe. There is no mounted block device in this profile. */
#include "fpr.h"
#include "spi.h"
static V sd_probe(V unused) {
  static int ready;
  uint32_t header[128];
  if (!ready) ready = init_card() == 0;
  return TAG(ready && read_block(SLOT_BLOCK,header) && header[0] == MAGIC_SLOT);
}
FPR_FN(fpr_g_Sys_x2empuReadSlot, sd_probe, 1);

#include "qlink_sruart.h"
/* Framed output remains visible after qhost starts sending input. */
static V report(V data) {
  str_t *s = (str_t *)data;
  for (uw i=0; i<s->len; i++) qcon_putc(s->bytes[i]);
  qcon_putc('\n');
#ifdef MPU_WINDOW_TEST
  /* Let the host acknowledge the test trace before another long
   * application update. Normal desktop builds never wait for a host. */
  if (qport_session(&qlink_board_port)) qcon_drain(1000);
#endif
  return TAG(1);
}
FPR_FN(fpr_g_Sys_x2empuReport, report, 1);

/* Synthetic pressure only in the board test, outside the production
 * backend. Keep the interrupted process blocked waiting for Render. */
static V fault(V op) {
  static uw pid, tested;
  static void *blocks[96];
  switch (UNTAG(op)) {
  case 1:
    pid = fpr_current_pid();
    return TAG(pid);
  case 2: {
    unsigned count = 0;
    while (count < 96 && buddy_free_bytes() >= 262144) {
      int busy = 0;
      void *p = buddy_alloc_try(65536-FPR_BUDDY_HEADER,&busy);
      if (!p) break;
      blocks[count++] = p;
    }
    uw left = buddy_free_bytes();
    /* Sample complete scans while the uncommitted back page and the
     * artificial resident set coexist. */
    volatile uint32_t *v = (volatile uint32_t *)MPU_SCANOUT;
    uint32_t start = v[0] >> 16;
    for (int i=0;i<250000 && (((v[0]>>16)-start)&65535)<2;i++) {}
    tested = (((v[0]>>16)-start)&65535)>=2 && v[1]==0x636a95d2 && v[2]==0;
    while (count) buddy_free(blocks[--count]);
    return TAG(left);
  }
  case 3: return TAG(tested);
  default: {
    uw target = pid;
    pid = 0;
    return TAG(target);
  }
  }
}
FPR_FN(fpr_g_Sys_x2empuFault, fault, 1);
