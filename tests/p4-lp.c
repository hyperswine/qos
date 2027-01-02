/* QEMU virt: run the real RV32 Builtin supervisor against deterministic
 * heartbeats. Only the clock, memory mapping and test exit are simulated. */
#include "builtin.h"
#include <stdint.h>
static unsigned box[29], tick;
/* what the fixture expects of the three things the policy can do besides
 * write its slots */
static unsigned lights, resets_stall, resets_button, stall_reset_at, button_reset_at;
static int frozen(void) { return tick >= 5000 && !resets_stall; }
static int button_down(void) {
    return tick <= 400                         /* down since before the LP started: nothing */
        || (tick >= 2000 && tick <= 2001)      /* contact bounce: not a press */
        || (tick >= 2100 && tick <= 2109)      /* a press */
        || (tick >= 8000 && tick <= 8350);     /* held past the reset: asked for once */
}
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
        /* seconds and the sample within the second, on the LP's own count */
        CHECK(box[24] == tick / 100 && box[27] == tick % 100);
        CHECK(lights == tick);
        /* bounce is no press; ten samples held and let go is one */
        if (tick <= 400) CHECK(box[26] == 301 && box[25] == 0);
        if (tick == 2099) CHECK(box[25] == 0 && box[26] == 0);
        if (tick == 2105) CHECK(box[25] == 0 && box[26] == 6);
        if (tick >= 2110 && tick < 8000) CHECK(box[25] == 1 && box[26] == 0);
        /* no reset is asked for until the build's figure is set and passed */
        if (tick < 5400) CHECK(!resets_stall && !resets_button && !box[28]);
        if (tick == 5600) CHECK(resets_stall == 1 && stall_reset_at >= 5498 && stall_reset_at <= 5502);
        if (tick == 8400) CHECK(resets_button == 1 && button_reset_at >= 8298 && button_reset_at <= 8302);
        if (tick == 8400) CHECK(box[25] == 1 && box[26] == 0); /* a hold that ended in a reset was not a press */
        if (tick > button_reset_at && button_reset_at) CHECK(resets_button == 1);
        if (tick == 20000) finish(box[8] == 3 && !box[7] && resets_stall == 1 && resets_button == 1);
    }
    ++tick;
    box[22] = box[23] = 1;
    box[21] = tick >= 4000 && !resets_stall ? 500 : 0; /* a reset after 5 s, once */
    box[0] = frozen() ? 4999 : tick <= 350 ? 0 : tick <= 710 ? 1 : tick <= 1011 ? 2 : tick;
    box[1] = tick >= 1200 && tick <= 1500 ? 101 : tick % 31 + 1; /* repeated heartbeat rollover */
    box[17] = 2*tick;
    box[18] = 3*tick;
    return unit;
}
static V read_slot(V slot) {
    unsigned n = UNTAG(slot);
    CHECK(n < 29);
    return TAG(box[n]);
}
static V write_slot(V slot, V value) {
    unsigned n = UNTAG(slot);
    CHECK((n >= 4 && n <= 13) || n == 19 || n == 20 || (n >= 24 && n <= 28));
    CHECK(n == 4 || (box[4] & 1));
    box[n] = UNTAG(value);
    return V_UNIT;
}
/* the light: half of each second while all is well, five flashes a second
 * while a hart is in alarm; once a pass, inside the versioned update */
static V light(V level) {
    unsigned s = (tick - 1) % 100, alarm = box[7] >= 300 || box[11] >= 300;
    CHECK(box[4] & 1);
    CHECK((unsigned)UNTAG(level) == (alarm ? s % 20 < 10 : s < 50));
    ++lights;
    return V_UNIT;
}
static V button(V unit) { (void)unit; return TAG(button_down()); }
/* a reset: only for a hart past the build's figure, or the button held 3 s,
 * with the reason already published and the update closed */
static V reset(V reason) {
    unsigned why = UNTAG(reason);
    CHECK(!(box[4] & 1) && box[28] == why);
    if (why == 1) { CHECK(box[21] == 500 && box[7] == 500); if (!resets_stall++) stall_reset_at = tick; }
    else if (why == 3) { CHECK(box[26] == 300); if (!resets_button++) button_reset_at = tick; }
    else finish(0);
    return V_UNIT;
}
FPR_FN(fpr_g_Monitor_x2elight, light, 1);
FPR_FN(fpr_g_Monitor_x2ebutton, button, 1);
FPR_FN(fpr_g_Monitor_x2ereset, reset, 1);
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
    box[26] = 301; /* as the HP side leaves it (monitor.h) */
    fpr_fn_main();
    finish(0);
}
