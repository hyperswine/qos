/* trap.c -- nothing here expects a trap: say which one and where, and stop. */
#include "p4.h"

__attribute__((aligned(64), interrupt("machine"))) void p4_trap(void) {
  uint32_t cause, pc, value;
  __asm__ volatile("csrr %0, mcause" : "=r"(cause));
  __asm__ volatile("csrr %0, mepc" : "=r"(pc));
  __asm__ volatile("csrr %0, mtval" : "=r"(value));
  p4_console_seize();
  p4_puts("P4 trap cause ");
  p4_hex(cause);
  p4_puts(" pc ");
  p4_hex(pc);
  p4_puts(" value ");
  p4_hex(value);
  p4_puts("\n");
  for (;;) __asm__ volatile("wfi");
}
