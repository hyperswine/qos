/* Physical progress, not timers. One writer per heartbeat. Slot zero
 * value means unarmed. Frame counters are mirrored by their owner. */
#include "monitor.h"
#if !defined(P4_TWO_CORES) || defined(P4_PERSIST)
#error LP supervision requires a RAM build with both HP cores
#endif

static void lp_beat(unsigned core) {
    static uint32_t seq[2];
    if (++seq[core] == 1000000) seq[core] = 1;
    if (core) {
        LP_BOX[17] = net_stats.frames_in & 0x3fffffff;
        LP_BOX[18] = net_stats.frames_out & 0x3fffffff;
    }
    LP_BOX[core] = seq[core];
}

struct lp_sample {
    uint32_t tick, age[2], trips[2], peak[2], rx, tx;
};
static int lp_sample(struct lp_sample *s) {
    for (int attempt = 0; attempt < 32; attempt++) {
        uint32_t version = LP_BOX[4];
        if (!version || (version & 1)) continue;
        __asm__ volatile("fence iorw,iorw" ::: "memory");
        s->tick = LP_BOX[5];
        for (unsigned i = 0; i < 2; i++) {
            s->age[i] = LP_BOX[7+4*i];
            s->trips[i] = LP_BOX[8+4*i];
            s->peak[i] = LP_BOX[9+4*i];
        }
        s->rx = LP_BOX[19];
        s->tx = LP_BOX[20];
        __asm__ volatile("fence iorw,iorw" ::: "memory");
        if (version == LP_BOX[4]) return 1;
    }
    return 0;
}
static void lp_report(void) {
    static uint64_t due;
    static uint32_t last;
    uint64_t now = p4_now_us();
    if (now < due) return;
    due = now + 5000000;
    struct lp_sample s;
    if (!lp_sample(&s) || last == s.tick || LP_BOX[15]) {
        say("P4 LP: unavailable or stale\n");
        return;
    }
    last = s.tick;
    say("P4 LP tick="); p4_dec(last);
    for (int i = 0; i < 2; ++i) {
        say(i ? " network=" : " scheduler=");
        p4_dec(s.age[i]); say("/"); p4_dec(s.peak[i]); say("/"); p4_dec(s.trips[i]);
    }
    say(" rx="); p4_dec(s.rx); say(" tx="); p4_dec(s.tx); say("\n");
}

#ifdef P4_MANAGER_TEST
/* Before join, deliberately stop each HP loop separately. Never exercise
 * this path during normal service. The LP must keep sampling both. */
static unsigned test_stage;
static void lp_peer_test(void) {
    while (__atomic_load_n(&test_stage, __ATOMIC_ACQUIRE) == 0) lp_beat(1);
    p4_delay_us(3400000);
    while (__atomic_load_n(&test_stage, __ATOMIC_ACQUIRE) == 1) lp_beat(1);
}
static int lp_selftest(void) {
    struct lp_sample s;
    lp_beat(0);
    p4_delay_us(3400000);
    if (!lp_sample(&s) || s.age[0] != 300 || s.trips[0] != 1 ||
        s.trips[1] || !LP_BOX[1]) return 0;
    say("P4 LP: scheduler stall detected\n");
    __atomic_store_n(&test_stage, 1, __ATOMIC_RELEASE);
    uint64_t start = p4_now_us();
    while (p4_now_us() - start < 3250000) lp_beat(0);
    if (!lp_sample(&s) || s.age[1] != 300 || s.age[0] >= 10 ||
        s.trips[0] != 1 || s.trips[1] != 1) return 0;
    say("P4 LP: network stall detected\n");
    while (p4_now_us() - start < 3700000) lp_beat(0);
    if (!lp_sample(&s) || s.age[0] >= 10 || s.age[1] >= 10 ||
        s.trips[0] != 1 || s.trips[1] != 1) return 0;
    __atomic_store_n(&test_stage, 2, __ATOMIC_RELEASE);
    say("P4 LP: both recovered PASS\n");
    return 1;
}
#endif
