/* p4.h -- the ESP32-P4 pieces the bare-metal Wi-Fi and network code share.
 *
 * Intent: QOS on the ESP32-P4 Function EV board runs without ESP-IDF. This
 * header is the board's small common ground: register access, the UART0
 * console the ROM left set up at 115,200 baud, and SYSTIMER unit 0 as a
 * microsecond clock. Register addresses and the clock set-up were
 * qualified on the board in fprisc machine/builtin/esp32p4/baremetal.
 */
#ifndef QOS_P4_H
#define QOS_P4_H
#include <stdint.h>

#define REG(address) (*(volatile uint32_t *)(uintptr_t)(address))
#define BIT(n) (UINT32_C(1) << (n))

void p4_putc(char c);
void p4_puts(const char *text);
void p4_hex(uint32_t value);      /* 8 digits */
void p4_hex8(uint8_t value);      /* 2 digits */
void p4_dec(uint32_t value);
int p4_getc(void);                /* a received byte, or -1 */
uint32_t p4_read(uint8_t *into, uint32_t max); /* the bytes received so far, up to max */
void p4_console_baud(uint32_t baud);
void p4_console_drain(void);
int p4_console_overran(void);

int p4_seed(void);
void p4_clock_init(void);
uint64_t p4_now_us(void);
void p4_delay_us(uint32_t us);
/* Called while this code waits on hardware: in every p4_delay_us of a
 * millisecond or more, and while wifi.c waits for the C6 to answer. Does
 * nothing unless a kernel supplies one (kernel.c, for the network core). */
void p4_waiting(void);
/* A trap is about to print and stop: p4_putc no longer waits for the other
 * core's turn on the UART, which the trapped core itself may hold. */
void p4_console_seize(void);

/* The chip's revision from its fuses, major * 100 + minor. */
uint32_t p4_revision(void);
/* 1 on the revisions this code's ROM addresses, PLL codes and cache layout
 * are for (0.1 up to, not including, 3.0; run on 1.x). 0 after saying which
 * revision this is: callers stop there, so no ROM address is jumped to on
 * a chip it may not belong to. */
int p4_revision_known(void);

/* clock.c. The analog control bus: `select` is the block's master-select
 * bit in ANA_CONF2. 1, or 0 when the bus stayed busy. */
int p4_ana_read(uint8_t block, uint32_t select, uint8_t reg, uint8_t *value);
int p4_ana_write(uint8_t block, uint32_t select, uint8_t reg, uint8_t value);
/* CPU from the 40 MHz crystal to 360 MHz: 1, or 0 if the PLL did not calibrate
 * (the CPU then stays on the crystal). */
int p4_cpu_fast(void);
uint32_t p4_cpu_pace(void);
#endif
