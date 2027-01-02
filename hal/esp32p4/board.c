/* board.c -- see p4.h: the console and the clock. */
#include "p4.h"

enum { UART0 = 0x500ca000, UART_STATUS = UART0 + 0x1c, FIFO_CAPACITY = 128 };

#ifdef P4_TWO_CORES
static unsigned uart, seized;
void p4_console_seize(void) { __atomic_store_n(&seized, 1, __ATOMIC_RELEASE); }
#else
void p4_console_seize(void) {}
#endif
__attribute__((weak)) void p4_waiting(void) {}

void p4_putc(char c) {
#ifdef P4_TWO_CORES
  /* Serialize FIFO check + write. Lines from different cores may interleave.
   * After a trap nobody waits: the trapped core may be the holder, and its
   * message matters more than a clean line. */
  while (__atomic_exchange_n(&uart, 1, __ATOMIC_ACQUIRE) && !__atomic_load_n(&seized, __ATOMIC_ACQUIRE)) {}
#endif
  /* TX FIFO count is STATUS[23:16] */
  while (((REG(UART_STATUS) >> 16) & 0xffu) >= FIFO_CAPACITY) {}
  REG(UART0) = (uint8_t)c;
#ifdef P4_TWO_CORES
  __atomic_store_n(&uart, 0, __ATOMIC_RELEASE);
#endif
}
void p4_puts(const char *text) { while (*text) p4_putc(*text++); }
void p4_hex8(uint8_t v) { p4_putc("0123456789abcdef"[v >> 4]); p4_putc("0123456789abcdef"[v & 15]); }
void p4_hex(uint32_t v) { for (int i = 3; i >= 0; i--) p4_hex8((uint8_t)(v >> (8 * i))); }
void p4_dec(uint32_t v) {
  char d[10];
  int n = 0;
  do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v);
  while (n) p4_putc(d[--n]);
}
/* The console's speed, set by scaling the divider the ROM left for
 * 115,200, so the UART's source clock need not be known here. Call it with
 * nothing left to send. */
void p4_console_baud(uint32_t baud) {
  enum { CLKDIV = UART0 + 0x14, UPDATE = UART0 + 0x98, FSM = UART0 + 0x70 };
  static uint32_t at_115200; /* the divider in sixteenths */
  if (!at_115200) at_115200 = (REG(CLKDIV) & 0xfffu) * 16 + ((REG(CLKDIV) >> 20) & 15u);
  uint32_t d = (uint32_t)(((uint64_t)at_115200 * 115200u + baud / 2) / baud);
  REG(CLKDIV) = (REG(CLKDIV) & ~(0xfffu | 15u << 20)) | (d / 16) | (d % 16) << 20;
  REG(UPDATE) |= 1;
  while (REG(UPDATE) & 1) {}
}
/* Everything written has left the pin. */
void p4_console_drain(void) {
  enum { FSM = UART0 + 0x70 };
  while ((REG(UART_STATUS) >> 16) & 0xffu) {}
  while ((REG(FSM) >> 4) & 15u) {}
}
/* 1 once, if received bytes were lost because nobody read them in time. */
int p4_console_overran(void) {
  enum { INT_RAW = UART0 + 0x04, INT_CLR = UART0 + 0x10, RX_OVERFLOW = 1u << 4 };
  if (!(REG(INT_RAW) & RX_OVERFLOW)) return 0;
  REG(INT_CLR) = RX_OVERFLOW;
  return 1;
}
/* Received bytes, up to max: the count is read once and that many are
 * taken, as ESP-IDF's driver does. The count lives in the UART's own
 * 40 MHz clock domain, so for a few of its cycles after a byte is taken
 * the count still includes it; on the 360 MHz CPU clock the next look came
 * inside that time and read bytes that were not there. One microsecond
 * (40 UART clock cycles) passes here before anyone can look again. */
uint32_t p4_read(uint8_t *into, uint32_t max) {
  uint32_t n = REG(UART_STATUS) & 0xffu;
  if (n > max) n = max;
  for (uint32_t i = 0; i < n; i++) into[i] = (uint8_t)REG(UART0);
  if (n) p4_delay_us(1);
  return n;
}
int p4_getc(void) {
  uint8_t b;
  return p4_read(&b, 1) ? b : -1;
}

/* EFUSE block 1 word 2 (ESP-IDF efuse_ll.h): minor in bits 3:0, major in
 * bits 5:4 with its top bit at 23. */
uint32_t p4_revision(void) {
  uint32_t word = REG(0x5012d04c);
  return ((word >> 23 & 1) << 2 | (word >> 4 & 3)) * 100 + (word & 15);
}
int p4_revision_known(void) {
  uint32_t r = p4_revision();
  if (r >= 1 && r < 300) return 1;
  p4_puts("P4 STOP: chip revision "); p4_dec(r / 100); p4_putc('.'); p4_dec(r % 100);
  p4_puts(" is not one this code knows the ROM and clock settings of (0.1 to 2.x)\n");
  return 0;
}

/* SYSTIMER unit 0 on the 40 MHz crystal, divided by 2.5: 16 ticks a microsecond. */
#define TIMER(offset) REG(0x500e2000u + (offset))
enum {
  CLOCK_APB = 0x500e601c, CLOCK_ROOT = 0x500e6098,
  TIMER_APB_EN = 1u << 23, TIMER_ROOT_EN = 1u << 30, TIMER_RC_FAST = 1u << 29,
  CONF = 0x00, UNIT0_OP = 0x04, UNIT0_HI = 0x40, UNIT0_LO = 0x44,
  CLK_FORCE = 1u << 31, UNIT0_WORK = 1u << 30, UNIT0_STALL = 3u << 27,
  VALUE_VALID = 1u << 29, UPDATE = 1u << 30, TICKS_PER_US = 16
};

void p4_clock_init(void) {
  REG(CLOCK_APB) |= TIMER_APB_EN;
  REG(CLOCK_ROOT) = (REG(CLOCK_ROOT) & ~TIMER_RC_FAST) | TIMER_ROOT_EN;
  TIMER(CONF) = (TIMER(CONF) & ~UNIT0_STALL) | CLK_FORCE | UNIT0_WORK;
}

uint64_t p4_now_us(void) {
#ifdef P4_TWO_CORES
  /* UPDATE and the latched high/low pair form one transaction. */
  static unsigned snapshot;
  while (__atomic_exchange_n(&snapshot, 1, __ATOMIC_ACQUIRE)) {}
#endif
  TIMER(UNIT0_OP) = UPDATE;
  while (!(TIMER(UNIT0_OP) & VALUE_VALID)) {}
  uint64_t high = TIMER(UNIT0_HI) & 0xfffffu;
  uint32_t low = TIMER(UNIT0_LO);
#ifdef P4_TWO_CORES
  __atomic_store_n(&snapshot, 0, __ATOMIC_RELEASE);
#endif
  return ((high << 32) | low) / TICKS_PER_US;
}

void p4_delay_us(uint32_t us) {
  uint64_t end = p4_now_us() + us;
  /* short waits are timings; only the long ones leave room for other work */
  while (p4_now_us() < end) if (us >= 1000) p4_waiting();
}

/* The compiler may call these for a structure copy or a cleared array.
 * Weak: a kernel links the runtime's faster ones. */
__attribute__((weak)) void *memcpy(void *to, const void *from, __SIZE_TYPE__ n) {
  uint8_t *t = to;
  const uint8_t *f = from;
  while (n--) *t++ = *f++;
  return to;
}
__attribute__((weak)) void *memset(void *to, int v, __SIZE_TYPE__ n) {
  uint8_t *t = to;
  while (n--) *t++ = (uint8_t)v;
  return to;
}
