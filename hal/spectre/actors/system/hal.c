/* hal.c -- System.qa's board hooks on a Spectre board (Simple-Risc on the
 * Tang Nano 20K): boot, the console over qlink, the timebase.
 *
 * Everything else is shared with QEMU virt: fprisc's virt machine layer
 * (built with the hal_mtime / hal_timer_arm / hal_putc / hal_poweroff names
 * remapped, as for the Spectre boot image), QOS's RV32 PLIC driver (the
 * Simple-Risc PLIC and CLINT have virt's layout for hart 0), and the device
 * table generated from bsp/spectre84/board.json: blk (SD over SPI), net (no
 * NIC), and con0, in0, clk0, hf0, aud0 on qlink. Simple-Risc's CLINT counts
 * CPU cycles; the runtime's timebase is 10 MHz, converted here. */
#include "fpr.h"
#include "servo.h"
#include "qlink_sruart.h"
#ifdef SPECTRE_MPU
#include "mpu.h"
#else
#define MPU_UART 0x10000000u
#endif

extern uint64_t spectre_raw_ticks(void);
extern void spectre_raw_arm(uw, uint64_t);
#ifndef CORE_MHZ /* the board build passes -DCORE_MHZ */
#define CORE_MHZ 84
#endif
static uint64_t boot_ticks;
static uint32_t uptime_ms(void) { return (uint32_t)((spectre_raw_ticks() - boot_ticks) / (CORE_MHZ * 1000u)); }

#ifdef SPECTRE_MPU
extern char _heap_start[], _heap_end[], _stack_top[];
static void bound(const char *name, uintptr_t address) {
  while (*name) hal_putc(*name++);
  for (int bit = 28; bit >= 0; bit -= 4)
    hal_putc("0123456789abcdef"[(address >> bit) & 15]);
}
#endif

void fpr_builtin_main(void) {
#ifdef SPECTRE_MPU
  bound("MPU heap ", (uintptr_t)_heap_start);
  bound("..", (uintptr_t)_heap_end);
  bound(" stack ", (uintptr_t)_stack_top);
  bound(" scan ", MPU_SCAN_BASE);
  hal_putc('\n');
#endif
#ifdef SPU_BAUD
  /* A server's link carries its connections, so its speed is the board's
   * network speed: the Spectre-SPU build names a rate above the loader's
   * 115200 (tools/build-spectre-spu.sol SERVER_BAUD). The lines above went
   * out at the old rate; the UART applies the new divider once they have
   * left its queue. */
  { volatile uint32_t *u = (volatile uint32_t *)MPU_UART;
    while (!(u[1] & 1)) {}
    u[4] = (CORE_MHZ * 1000000u + SPU_BAUD / 2u) / SPU_BAUD; }
#endif
  boot_ticks = spectre_raw_ticks();
  qcon_init(uptime_ms);
  fpr_rt_init();
  fpr_hart_main(0);
}

/* the runtime's own lines (boot messages, panics) go out raw, outside
 * qlink frames: qhost shows raw bytes whether or not a session is open, and
 * a panic must not depend on the link (docs/2026-11-18-QLINK.md). Frames are
 * written whole on this one hart, so raw bytes never land inside one. */
void hal_putc(char c) {
  volatile uint32_t *u = (volatile uint32_t *)MPU_UART;
  if (c == '\n') { while (!(u[1] & 1)) {} u[0] = '\r'; }
  while (!(u[1] & 1)) {}
  u[0] = (uint8_t)c;
}

void hal_poweroff(int code) {
  (void)code;
  qcon_drain(2000);
  for (;;)
    ;
}

uint64_t hal_mtime(void) {
  uint64_t n = spectre_raw_ticks() - boot_ticks;
  return n / CORE_MHZ * 10 + (n % CORE_MHZ) * 10 / CORE_MHZ;
}
void hal_timer_arm(uw hart, uint64_t delta) {
  spectre_raw_arm(hart, delta / 10 * CORE_MHZ + ((delta % 10) * CORE_MHZ + 9) / 10);
}
