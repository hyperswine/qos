#ifndef P4_MONITOR_H
#define P4_MONITOR_H
#include "../p4.h"
#define LP_BOX ((volatile uint32_t *)0x5010f800u)
extern const uint32_t lp_image[], lp_end[];
enum { LP_WORDS = 29, LP_STORE = 0x5011002c, LP_MARK = 0x5105, LP_RESETS_IN_A_ROW = 3 };
#ifndef P4_LP_RESET_SECONDS
#define P4_LP_RESET_SECONDS 0
#endif
#ifndef P4_LP_LIGHT_PIN
#define P4_LP_LIGHT_PIN -1
#endif
#ifndef P4_LP_BUTTON_PIN
#define P4_LP_BUTTON_PIN -1
#endif
_Static_assert(P4_LP_LIGHT_PIN < 16 && P4_LP_BUTTON_PIN < 16, "the LP core reaches pads 0 to 15 only");
_Static_assert(P4_LP_LIGHT_PIN < 0 || P4_LP_LIGHT_PIN != P4_LP_BUTTON_PIN, "the light and the button need a pad each");
/* A pad for the LP core: LP_IOMUX pad n is at 0x08 + 4n; bit 4 hands the
 * pad to the LP side, 3 pulls up, 10 enables input. LP_GPIO 0x18 enables
 * the output. */
static void lp_pad(int pad, int output) {
    if (pad < 0) return;
    REG(0x50120000) |= BIT(20); /* LPPERI: the LP IO MUX's clock */
    REG(0x5012b000) |= 1;
    REG(0x5012b008 + 4 * pad) = BIT(4) | BIT(10) | (output ? 0 : BIT(3));
    if (output) { REG(0x5012a010) = BIT(pad); REG(0x5012a018) = BIT(pad); }
    else REG(0x5012a01c) = BIT(pad);
}
/* What the last boot's LP left, if it reset the board: said once, and
 * counted. After LP_RESETS_IN_A_ROW of them with no boot lasting between,
 * the LP is not given the reset again: a fault that comes back every time
 * is one to look at, not to loop on. lp_report clears the count once this
 * boot has lasted (service.inc). */
static int lp_reset_allowed(void) {
    uint32_t left = REG(LP_STORE);
    if ((left >> 16) != LP_MARK) return 1;
    uint32_t row = (left >> 8) & 255u, why = left & 255u;
    p4_puts("P4 LP: the last reset was the LP's: ");
    p4_puts(why == 3 ? "the button was held" : why == 2 ? "hart 1 made no progress" : "hart 0 made no progress");
    p4_puts(", "); p4_dec(row); p4_puts(" in a row\n");
    if (row < LP_RESETS_IN_A_ROW) return 1;
    p4_puts("P4 LP: that is the limit: this boot is watched but not reset\n");
    return 0;
}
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
    for (unsigned i = 0; i < LP_WORDS; ++i) LP_BOX[i] = 0;
    int may_reset = lp_reset_allowed();
    LP_BOX[21] = may_reset ? P4_LP_RESET_SECONDS * 100u : 0;
    LP_BOX[22] = P4_LP_LIGHT_PIN + 1;
    LP_BOX[23] = P4_LP_BUTTON_PIN + 1; /* a held button is a person, not a fault that repeats */
    LP_BOX[26] = 301;                  /* a hold counts from a release (manager.fpr) */
    lp_pad(P4_LP_LIGHT_PIN, 1);
    lp_pad(P4_LP_BUTTON_PIN, 0);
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
