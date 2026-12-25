/* UART-loaded machine-mode qualification. Runs in 12 KiB of fast RAM.
 * The next 256 bytes hold counters. No SD or flash accesses. */
#include "board.h"
#define MSIP REG(MPU_CLINT)
#define CMP REG(MPU_CLINT + 0x4000)
#define CMPH REG(MPU_CLINT + 0x4004)
#define NOW REG(MPU_CLINT + 0xbff8)
#define HIGH REG(MPU_CLINT + 0xbffc)
#define ENABLE REG(MPU_PLIC + 0x2000)
#define CLAIM REG(MPU_PLIC + 0x200004)
#define INTERVAL (CORE_MHZ * 1000u)
typedef struct {
  unsigned traps, msip, ticks, deadline, late, claims, acks, bytes, err;
} Counters;
#define state (*(volatile Counters *)(MPU_FAST + 12288))
static void put(char c) {
  while (!(UART_STATUS & 1)) {
  }
  UART_TX = c;
}
static void text(const char *s) {
  while (*s)
    put(*s++);
}
static void number(unsigned n) {
  put(' ');
  for (int i = 28; i >= 0; i -= 4)
    put("0123456789abcdef"[(n >> i) & 15]);
}
static void arm(unsigned next) {
  state.deadline = next;
  CMPH = ~0u;
  CMP = next;
  CMPH = HIGH;
}
__attribute__((interrupt("machine"), aligned(4))) static void trap(void) {
  unsigned cause, pc;
  asm volatile("csrr %0, mcause" : "=r"(cause));
  if (cause == 0x80000007) {
    unsigned late = NOW - state.deadline;
    if (late > state.late)
      state.late = late;
    state.ticks++;
    arm(state.deadline + INTERVAL);
  } else if (cause == 0x8000000b) {
    unsigned src = CLAIM;
    state.claims++;
    if (src != 10 || !(UART_STATUS & 2))
      state.err |= 1;
    while (UART_STATUS & 2) {
      if ((UART_RX & 255) != (65 + state.bytes % 26))
        state.err |= 2;
      state.bytes++;
    }
    CLAIM = src;
    state.acks++;
  } else if (cause == 0x80000003) {
    MSIP = 0;
    state.msip++;
  } else if (cause == 11 || cause == 3 || cause == 2) {
    state.traps = state.traps * 16 + cause;
    asm volatile("csrr %0,mepc" : "=r"(pc));
    asm volatile("csrw mepc,%0" ::"r"(pc + 4));
  } else {
    text("ERR trap");
    number(cause);
    put(10);
    for (;;) {
    }
  }
}
void rom_main(void) {
  asm volatile("csrw mie,zero; csrw mstatus,zero; csrw mtvec,%0" ::"r"(trap));
  UART_CTRL = 4;
  for (unsigned i = 0; i < sizeof(Counters); i++)
    ((volatile uint8_t *)&state)[i] = 0;
  asm volatile(".option push; .option norvc; ecall; ebreak; .word 0xffffffff; "
               ".option pop");
  unsigned x = 5, old, multiplied;
  asm volatile("c.addi %0, 1" : "+r"(x));
  asm volatile("mul %0,%1,%1" : "=r"(multiplied) : "r"(x));
  SDRAM[0] = 3;
  asm volatile("amoadd.w %0,%2,(%1)"
               : "=r"(old)
               : "r"(SDRAM), "r"(multiplied)
               : "memory");
  if (old != 3 || SDRAM[0] != 39 || x != 6 || state.traps != 0xb32)
    state.err |= 4;
  REG(MPU_PLIC + 40) = 1;
  REG(MPU_PLIC + 0x200000) = 0;
  ENABLE = 1u << 10;
  UART_CTRL = 5;
  asm volatile("csrw mie,%0; csrsi mstatus,8" ::"r"(0x888));
  MSIP = 1;
  unsigned idle = NOW;
  arm(idle + INTERVAL * 10);
  asm volatile("wfi");
  unsigned waited = NOW - idle;
  if (!state.ticks || waited < INTERVAL * 10 || waited > INTERVAL * 11)
    state.err |= 8;
  text("START\n");
  unsigned start = NOW;
  unsigned loops = 0;
  while (NOW - start < 2000u * INTERVAL) {
    unsigned i = (loops & 4095) + 1;
    SDRAM[i] = loops;
    if (SDRAM[i] != loops)
      state.err |= 16;
    loops++;
  }
  unsigned elapsed = NOW - start;
  asm volatile("csrci mstatus,8");
  text("DONE");
  number(elapsed);
  number(loops);
  number(state.ticks);
  number(state.late);
  number(state.claims);
  number(state.acks);
  number(state.bytes);
  number(state.msip);
  number(state.traps);
  number(waited);
  number(UART_STATUS & 4);
  number(state.err);
  put(10);
  for (;;) {
  }
}
