#include "builtin.h"
#include <stdint.h>
#define BOX ((volatile uint32_t *)0x5010f800u)
/* LP_TIMER_UPDATE and MAIN_BUF1_LOW. This timer continues while HP
 * progress stops. Unsigned subtraction tolerates counter wrap. */
static uint32_t timer_ticks(void) {
    volatile uint32_t *timer = (volatile uint32_t *)0x50112000;
    timer[4] = 1u << 28;
    return timer[7];
}
static V sample_wait(V unit) {
    uint32_t start = timer_ticks();
    uint32_t period = BOX[2];
    while (timer_ticks() - start < period) {
        /* Avoid hammering the always-on peripheral bus between samples. */
        for (unsigned i = 0; i < 200; ++i) __asm__ volatile("nop");
    }
    return unit;
}
static V read_word(V slot) { return TAG(BOX[UNTAG(slot)]); }
static V write_word(V slot, V value) {
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    BOX[UNTAG(slot)] = UNTAG(value);
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    return V_UNIT;
}
/* The HP side chose the pads and set them up (monitor.h); slots 22 and 23
 * hold the pad's number plus one. LP_GPIO: set 0x0c, clear 0x10, in 0x30. */
#define LP_GPIO(offset) (*(volatile uint32_t *)(0x5012a000u + (offset)))
static V light(V level) {
    if (BOX[22]) LP_GPIO(UNTAG(level) ? 0x0c : 0x10) = 1u << (BOX[22] - 1);
    return V_UNIT;
}
/* wired to ground through the button, pulled up otherwise */
static V button(V unit) {
    (void)unit;
    return TAG(BOX[23] && !((LP_GPIO(0x30) >> (BOX[23] - 1)) & 1u));
}
/* LP_STORE0 outlives the reset: the mark, how many LP resets in a row
 * (the HP side clears the word once a boot has lasted), and why. Then
 * LP_SYS SYS_CTRL's software reset of the whole system. */
static V reset(V reason) {
    volatile uint32_t *store = (volatile uint32_t *)0x5011002cu;
    uint32_t before = *store, row = (before >> 16) == 0x5105u ? (before >> 8) & 255u : 0;
    if (row < 255) row++;
    *store = 0x51050000u | row << 8 | ((uint32_t)UNTAG(reason) & 255u);
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    *(volatile uint32_t *)0x50110008u |= 2u;
    /* The LP core is not reset with the rest and would go on sampling (on
     * the board it asked again every 10 ms). Its work is done: the next
     * kernel to boot loads it afresh. */
    for (;;) {}
    return V_UNIT;
}
FPR_FN(fpr_g_Monitor_x2elight, light, 1);
FPR_FN(fpr_g_Monitor_x2ebutton, button, 1);
FPR_FN(fpr_g_Monitor_x2ereset, reset, 1);
FPR_FN(fpr_g_Monitor_x2ewait, sample_wait, 1);
FPR_FN(fpr_g_Monitor_x2eread, read_word, 1);
FPR_FN(fpr_g_Monitor_x2ewrite, write_word, 2);
void fpr_cpanic(const char *msg) {
    (void)msg;
    BOX[15] = 1;
    for (;;) {}
}
extern V fpr_fn_main(void);
void lp_main(void) {
    static _Alignas(16) unsigned char heap[4096];
    fpr_set_tp(&fpr_harts[0]);
    fpr_builtin_heap_init(heap, heap + sizeof heap);
    BOX[3] = 1;
    BOX[16] = timer_ticks();
    while (!BOX[2]) BOX[16] = timer_ticks();
    fpr_fn_main();
}
void fpr_cpanic_n(const char *msg, uw len) { (void)len; fpr_cpanic(msg); }
