/* Closed scheduling domain for two byte counters, single hart and no IRQ.
 * A slot is owned by exactly one phase (empty, request, reply). */
#include "fpr.h"
extern V fpr_fn_turn(V, V);
typedef struct { uint8_t phase, state, input, output; } slot;
static volatile slot slots[2];
static V run_slot(V index) {
  uw i = UNTAG(index);
  if (i >= 2) return TAG(0);
  volatile slot *s = &slots[i];
  if (s->phase != 1) return TAG(0);
#ifdef UNBOUNDED_SERVICE
  while (s->phase == 1) {}
#endif
  V result = fpr_fn_turn(TAG(s->state), TAG(s->input));
  s->state = (uint8_t)UNTAG(result);
  s->output = s->state;
  s->phase = 2;
  return TAG(1);
}
FPR_FN(fpr_g_runSlot, run_slot, 1);

/* Qualification outside the priced window. Both actors can have a
 * pending request, but an unread reply also occupies the sole slot. */
extern V fpr_fn_roundBoth(V);
extern V fpr_fn_dispatch(V);
static int post(unsigned i, unsigned delta) {
  if (i >= 2 || delta > 255 || slots[i].phase) return 0;
  slots[i].input = delta;
  slots[i].phase = 1;
  return 1;
}
static int reply(unsigned i, unsigned expected) {
  if (slots[i].phase != 2 || slots[i].output != expected) return 0;
  slots[i].phase = 0;
  return 1;
}
void fpr_board_main(void) {
  int ok = !post(2, 1) && !post(0, 256) && post(0, 10) && !post(0, 11) &&
           post(1, 250) && fpr_fn_roundBoth(TAG(0)) == TAG(1) &&
           !post(0, 12) && reply(0, 10) && reply(1, 250) &&
           post(0, 23) && post(1, 20) && fpr_fn_roundBoth(TAG(0)) == TAG(1) &&
           reply(0, 33) && reply(1, 255) && fpr_fn_dispatch(TAG(0)) == TAG(0);
  /* QEMU virt test device. This wrapper is only for the emulator. */
  *(volatile uint32_t *)0x100000 = ok ? 0x5555 : 0x13333;
}
