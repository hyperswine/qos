/* psram_test.c -- a RAM-loaded check of psram.c: bring the memory up, then
 * prove every word of it holds its own value (an address-derived pattern
 * written to all of it before any is read back), time that, and run a
 * function copied into it. */
#include "p4.h"
#include "psram.h"

static uint32_t pattern(uint32_t i) { return i * 2654435761u ^ (i >> 7); }
static int forty_two(void) { return 42; }

void p4_main(void) {
  p4_clock_init();
  p4_delay_us(1500000);
  p4_puts("\nP4 PSRAM test\n");
  p4_puts("P4 CPU pace "); p4_dec(p4_cpu_pace());
  if (!p4_cpu_fast()) { p4_puts("\nP4 PSRAM FAIL: the CPU PLL did not calibrate\n"); return; }
  p4_puts(" then "); p4_dec(p4_cpu_pace()); p4_puts("\n");
  uint32_t bytes = psram_start();
  if (!bytes) { p4_puts("P4 PSRAM FAIL\n"); return; }
  p4_puts("P4 PSRAM bytes "); p4_dec(bytes); p4_puts("\n");
  volatile uint32_t *m = (volatile uint32_t *)PSRAM_BASE;
  uint32_t words = bytes / 4, bad = 0, first = 0;
  uint64_t t0 = p4_now_us();
  for (uint32_t i = 0; i < words; i++) m[i] = pattern(i);
  uint64_t t1 = p4_now_us();
  for (uint32_t i = 0; i < words; i++) if (m[i] != pattern(i)) { if (!bad) first = i; bad++; }
  uint64_t t2 = p4_now_us();
  p4_puts("P4 PSRAM write ms "); p4_dec((uint32_t)((t1 - t0) / 1000)); p4_puts(" read ms "); p4_dec((uint32_t)((t2 - t1) / 1000));
  p4_puts(" bad words "); p4_dec(bad);
  if (bad) { p4_puts(" first at word "); p4_hex(first); p4_puts(" holds "); p4_hex(m[first]); p4_puts(" wants "); p4_hex(pattern(first)); }
  p4_puts("\n");
  if (bad) { p4_puts("P4 PSRAM FAIL\n"); return; }
  /* code runs from it too */
  uint8_t *code = (uint8_t *)(PSRAM_BASE + 0x100000);
  const uint8_t *from = (const uint8_t *)forty_two;
  for (int i = 0; i < 64; i++) code[i] = from[i];
  psram_code_written();
  int got = ((int (*)(void))code)();
  p4_puts("P4 PSRAM code returned "); p4_dec((uint32_t)got); p4_puts(got == 42 ? "\nP4 PSRAM PASS\n" : "\nP4 PSRAM FAIL\n");
}
