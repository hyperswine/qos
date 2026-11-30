/* The raw PLIC driver (hal/virt/plic.fpr) against QEMU virt's PLIC registers:
 * masks across word boundaries and bit 31, then one real source (the 16550's
 * transmitter-empty interrupt) claimed, masked and re-armed. Nothing is bound
 * through Sys.irqBind, so the scheduler's drain never claims. */
#include "fpr.h"
#define REG(at) (*(volatile uint32_t *)(uintptr_t)(at))
#define UART_IER (*(volatile uint8_t *)0x10000001UL)
#define CHECK(test) do { if (!(test)) return TAG(__LINE__); } while (0)
extern void hal_irq_open(uw src);
extern sw hal_irq_claim(void);
extern void hal_irq_ack(uw src);
static uint32_t enabled(unsigned word) { return REG(0x0c002000UL + 0x80 * (2 * fpr_irq_hart) + 4 * word); }
static V check(V unit) {
  (void)unit;
  /* bit 31 and its neighbours, the next word, and no bit of another source */
  uw sources[] = {1, 30, 31, 32, 33, 63, 64, 95};
  uint32_t want[3] = {enabled(0), enabled(1), enabled(2)};
  for (unsigned i = 0; i < sizeof sources / sizeof *sources; i++) {
    uw s = sources[i];
    REG(0x0c000000UL + 4 * s) = 0;
    hal_irq_open(s);
    want[s / 32] |= 1u << (s % 32);
    CHECK(REG(0x0c000000UL + 4 * s) == 1);
    for (unsigned k = 0; k < 3; k++) CHECK(enabled(k) == want[k]);
  }
  CHECK(REG(0x0c200000UL + 0x1000 * (2 * fpr_irq_hart)) == 0);
  CHECK(hal_irq_claim() == 0);
  for (unsigned k = 0; k < 3; k++) CHECK(enabled(k) == want[k]);
  /* a real level source: claimed once, masked (only it), claimable again after ack */
  hal_irq_open(10); want[0] |= 1u << 10;
  for (int round = 0; round < 3; round++) {
    /* QEMU's PLIC pends when the line changes, so raise it afresh */
    UART_IER = 0; UART_IER = 2;
    sw got = 0;
    for (int spin = 0; spin < 10000000 && !got; spin++) got = hal_irq_claim();
    CHECK(got == 10);
    CHECK(enabled(0) == (want[0] & ~(1u << 10)));
    CHECK(enabled(1) == want[1] && enabled(2) == want[2]);
    CHECK(hal_irq_claim() == 0);
    hal_irq_ack(10);
    CHECK(enabled(0) == want[0]);
  }
  UART_IER = 0;
  return TAG(0);
}
FPR_FN(fpr_g_plicCheck, check, 1);
