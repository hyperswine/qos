#ifndef P4_MONITOR_H
#define P4_MONITOR_H
#include "../p4.h"
#define LP_BOX ((volatile uint32_t *)0x5010f800u)
extern const uint32_t lp_image[], lp_end[];
static int monitor_start(void) {
    enum { CLK = 0x50120000, RESET_LP = 0x50120008,
           BOOT = 0x50110018, APP = 0x50110028,
           PWR = 0x50115184, SLEEP = 0x50115188,
           WAKE = 0x5011518c, TRIGGER = 0x5011519c };
    volatile uint32_t *ram = (volatile uint32_t *)0x50108000u;
    unsigned bytes = (uintptr_t)lp_end - (uintptr_t)lp_image;
    if (p4_revision() != 103 || !bytes || bytes > 30 * 1024) return 0;
    /* ESP32-P4 hw_ver1 lp_core_ll.h and lp_system, lpperi, pmu
     * registers. Keep ROM data reserved. Set the direct reset vector to LP SRAM.
     * Via LP ROM the C6 failed its first CMD53 (RAW 0x8024). */
    REG(CLK) |= BIT(31);
    REG(WAKE) = 0;
    REG(PWR) |= BIT(30) | BIT(29);
    REG(SLEEP) |= BIT(31);
    p4_delay_us(1000);
    REG(RESET_LP) |= BIT(31);
    REG(RESET_LP) &= ~BIT(31);
    for (unsigned i = 0; i < 21; ++i) LP_BOX[i] = 0;
    for (unsigned i = 0; i < bytes/4; ++i) ram[i] = lp_image[i];
    REG(APP) = (uintptr_t)ram;
    REG(BOOT) = (uintptr_t)ram;
    REG(PWR) |= BIT(30) | BIT(29);
    REG(WAKE) = BIT(22);
    __asm__ volatile("fence iorw,iorw" ::: "memory");
    REG(TRIGGER) |= BIT(31);
    uint64_t end = p4_now_us() + 500000;
    while (!LP_BOX[3]) if (p4_now_us() >= end) return 0;
    p4_delay_us(1000);
    uint32_t initial = LP_BOX[16];
    p4_delay_us(100000);
    uint32_t timer_ticks = LP_BOX[16] - initial;
    if (timer_ticks < 1000 || timer_ticks > 100000) return 0;
    LP_BOX[2] = timer_ticks / 10;
    end = p4_now_us() + 500000;
    while (!LP_BOX[5]) if (p4_now_us() >= end) return 0;
    return 1;
}
#endif
