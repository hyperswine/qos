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
