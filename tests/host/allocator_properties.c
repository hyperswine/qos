/* Intent: Replay one allocation trace against the runtime linked by QOS.
 * Use offsets, never pointer values, in the cross-target digest. Each
 * operation checks ALL live payloads and accounts for every arena byte.
 * Run with tools/allocator-properties.sol. */
#include "fpr.h"
#include "../../hal/blk_hash.h"

#ifndef TEST_SEED
#define TEST_SEED 1984
#endif
#ifndef TEST_STEPS
#define TEST_STEPS 2048
#endif

#ifdef __riscv
/* QEMU virt, one hart, direct boot. No firmware, disk or C library. */
__asm__(".section .text.entry, \"ax\"\n"
        ".global _start\n_start:\n"
        "li sp, 0x81000000\ncall main\n"
        "li t0, 0x100000\nli t1, 0x5555\nsw t1, 0(t0)\n"
        "1: j 1b\n.previous\n");
void *memcpy(void *dst, const void *src, size_t n) {
    for (size_t i = 0; i < n; i++) ((uint8_t *)dst)[i] = ((const uint8_t *)src)[i];
    return dst;
}
static void emit(char c) {
    volatile uint8_t *uart = (volatile uint8_t *)0x10000000;
    while (!(uart[5] & 32)) {}
    *uart = (uint8_t)c;
}
#else
#include <stdio.h>
static void emit(char c) { putchar(c); }
#endif

static void text(const char *s) { while (*s) emit(*s++); }
static void hex(uint32_t n) {
    for (int i = 28; i >= 0; i -= 4) emit("0123456789abcdef"[(n >> i) & 15]);
}

enum { ARENA = 12288, MINIMUM = 64, SLOTS = 16 };
static _Alignas(MINIMUM) uint8_t arena[ARENA];
typedef struct { uint8_t *ptr; unsigned len; uint8_t pattern; } Slot;
static Slot slots[SLOTS];
static uint32_t rng = TEST_SEED, digest = 7;
static unsigned step;

static uint32_t draw(void) {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}
static void mix(uint32_t x) {
    uint8_t bytes[4] = { x, x >> 8, x >> 16, x >> 24 };
    digest = blk_hash_bytes(digest, bytes, sizeof bytes);
}
static int fail(const char *reason) {
    text("FAIL "); text(reason); text(" seed=0x"); hex(TEST_SEED);
    text(" step=0x"); hex(step); emit('\n');
    return 1;
}
static int intact(const Slot *s, unsigned len) {
    for (unsigned i = 0; i < len; i++)
        if (s->ptr[i] != (uint8_t)(s->pattern + i)) return 0;
    return 1;
}
static unsigned rounded(unsigned len) {
    unsigned size = MINIMUM;
    while (size < len + 8) size *= 2;
    return size;
}
static int audit(void) {
    unsigned used = 0, starts[SLOTS], ends[SLOTS];
    for (unsigned i = 0; i < SLOTS; i++) {
        const Slot *s = &slots[i];
        if (!s->ptr) continue;
        uw off = (uw)s->ptr - (uw)arena - 8;
        if (off >= ARENA || off % MINIMUM) return fail("address");
        uw size = buddy_block_usable_size(s->ptr) + 8;
        /* A failed grow can legally keep a partially absorbed buddy. */
        if (size < rounded(s->len) || size > ARENA - off ||
            (size & (size - 1)) || off % size) return fail("capacity");
        starts[i] = off;
        ends[i] = off + size;
        for (unsigned j = 0; j < i; j++)
            if (slots[j].ptr && starts[j] < ends[i] && ends[j] > starts[i])
                return fail("overlap");
        if (!intact(s, s->len)) return fail("payload");
        used += size;
        mix(off); mix(size);
    }
    if (buddy_free_bytes() != ARENA - used) return fail("accounting");
    mix(used);
    return 0;
}

int main(void) {
    buddy_init(arena, ARENA);
    if (buddy_free_bytes() != ARENA || buddy_alloc(~(uw)0)) return fail("initial");
    for (step = 1; step <= TEST_STEPS; step++) {
        Slot *s = &slots[draw() % SLOTS];
        unsigned action = draw() % 4;
        unsigned len = (draw() % 1024) + 1;
        if (action == 2) len = (MINIMUM << (draw() % 8)) - 8 + (draw() % 3) - 1;
        mix(action); mix(len);
        if (s->ptr && !action) {
            buddy_free(s->ptr);
            s->ptr = 0;
        } else {
            uint8_t *p = s->ptr ? buddy_realloc(s->ptr, len) : buddy_alloc(len);
            mix(p != 0);
            if (p) {
                uw off = (uw)p - (uw)arena;
                if (off < 8 || off >= ARENA || len > ARENA - off ||
                    buddy_block_usable_size(p) + 8 != rounded(len)) return fail("allocation");
                if (s->ptr) {
                    s->ptr = p;
                    if (!intact(s, s->len < len ? s->len : len)) return fail("realloc");
                }
                s->ptr = p;
                s->len = len;
                s->pattern = (uint8_t)(step + (s - slots) * 31);
                for (unsigned i = 0; i < len; i++) p[i] = (uint8_t)(s->pattern + i);
            }
        }
        if (audit()) return 1;
    }
    for (unsigned i = 0; i < SLOTS; i++) if (slots[i].ptr) buddy_free(slots[i].ptr);
    /* Both independent roots must be reusable at their original sizes. */
    void *big = buddy_alloc(8192 - 8), *small = buddy_alloc(4096 - 8);
    if (!big || !small || buddy_alloc(1) || buddy_free_bytes()) return fail("coalescing");
    buddy_free(small);
    buddy_free(big);
    if (buddy_free_bytes() != ARENA) return fail("leak");
    text("PASS "); hex(digest); emit('\n');
    return 0;
}
