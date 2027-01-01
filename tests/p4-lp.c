/* QEMU virt: run the real RV32 Builtin supervisor against deterministic
 * heartbeats. Only the clock, memory mapping and test exit are simulated. */
#include "builtin.h"
#include <stdint.h>
static unsigned box[21], tick;
static _Noreturn void finish(int ok) {
    *(volatile uint32_t *)0x100000 = ok ? 0x5555 : 0x13333;
    for (;;) {}
}
#define CHECK(x) do { if (!(x)) finish(0); } while (0)
static V sample(V unit) {
    if (tick) {
        CHECK(box[4] == 2*tick && box[5] == tick);
        CHECK(box[19] == tick*2 && box[20] == tick*3);
        if (tick <= 1200) CHECK(box[12] == 0 && box[11] == 0);
        if (tick > 1200 && tick < 1500) CHECK(box[11] == tick-1200 && !box[12]);
        if (tick == 1500) CHECK(box[11] == 300 && box[12] == 1 && !box[7]);
        if (tick == 1501) CHECK(!box[11] && box[12] == 1 && box[13] == 300);
        if (tick <= 350) CHECK(box[7] == 0 && box[8] == 0);
        if (tick == 650) CHECK(box[7] == 299 && box[8] == 0);
        if (tick >= 651 && tick <= 710) CHECK(box[7] == 300 && box[8] == 1);
        if (tick == 711) CHECK(!box[7] && box[8] == 1 && box[9] == 300);
        if (tick == 1011) CHECK(box[7] == 300 && box[8] == 2);
        if (tick == 20000) finish(box[8] == 2 && !box[7]);
    }
    ++tick;
    box[0] = tick <= 350 ? 0 : tick <= 710 ? 1 : tick <= 1011 ? 2 : tick;
    box[1] = tick >= 1200 && tick <= 1500 ? 101 : tick % 31 + 1; /* repeated heartbeat rollover */
    box[17] = 2*tick;
    box[18] = 3*tick;
    return unit;
}
static V read_slot(V slot) {
    unsigned n = UNTAG(slot);
    CHECK(n < 21);
    return TAG(box[n]);
}
static V write_slot(V slot, V value) {
    unsigned n = UNTAG(slot);
    CHECK((n >= 4 && n <= 13) || n == 19 || n == 20);
    CHECK(n == 4 || (box[4] & 1));
    box[n] = UNTAG(value);
    return V_UNIT;
}
FPR_FN(fpr_g_Monitor_x2ewait, sample, 1);
FPR_FN(fpr_g_Monitor_x2eread, read_slot, 1);
FPR_FN(fpr_g_Monitor_x2ewrite, write_slot, 2);
void fpr_cpanic(const char *msg) { (void)msg; finish(0); }
void fpr_cpanic_n(const char *msg, uw n) { (void)n; fpr_cpanic(msg); }
extern V fpr_fn_main(void);
void lp_main(void) {
    static _Alignas(16) unsigned char heap[4096];
    fpr_set_tp(&fpr_harts[0]);
    fpr_builtin_heap_init(heap, heap + sizeof heap);
    fpr_fn_main();
    finish(0);
}
