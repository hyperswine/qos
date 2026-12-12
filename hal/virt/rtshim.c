/* Intent: Weak runtime shims required by QOS Native images that fprisc's
 * machine/virt runtime omits (freestanding strlen and RV64 raw-unit I32 ARC
 * adapters).
 * Invariant: every symbol here is weak so an identical definition in fprisc
 * always wins at link time. */

/* rtshim.c -- what a QOS Native image needs that fprisc's machine/virt lacks.
 * Everything here is weak: the same symbol in fprisc wins. */
#include "fpr.h"
#include <stddef.h>

/* GCC 10 and later turn the runtime's own length loops into strlen calls, even
 * with -ffreestanding -fno-builtin; memshim.c has only mem*. The attribute
 * keeps this loop from becoming a call to itself. */
__attribute__((weak, optimize("no-tree-loop-distribute-patterns")))
size_t strlen(const char *s) {
  size_t n = 0;
  while (s[n]) n++;
  return n;
}

/* The I32 half of a raw library unit's ownership adapters. A 32-bit register
 * reads as an I32 since FP-RISC retired Word, and the raw backend emits I32
 * operations as calls to $arc.I32*. The builtin runtime has those (fprisc
 * machine/builtin/arc.c); this image links the core runtime and rawunit.c,
 * which at 0.17.0 stops at I64, although fprisc's own clint.fpr needs
 * I32.truncN. On RV64 an I32 is a tagged immediate, so there is nothing to own:
 * each adapter is the runtime's own operation (runtime/i32.c). rv32 links no
 * raw unit. */
#if __riscv_xlen == 64
#define RAW1(name) extern V fpr_g_I32_x2e##name##_call1(V); \
  __attribute__((weak)) V fpr_fn__x24arc_x2eI32##name(V a) { return fpr_g_I32_x2e##name##_call1(a); }
#define RAW2(name, sym) extern V fpr_g_I32_x2e##sym##_call2(V, V); \
  __attribute__((weak)) V fpr_fn__x24arc_x2eI32##name(V a, V b) { return fpr_g_I32_x2e##sym##_call2(a, b); }
RAW1(truncN)
RAW1(not)
RAW2(and, and)
RAW2(or, or)
RAW2(shl, shl)
RAW2(testBit, testBit)
RAW2(geU, geU)
RAW2(eq, _x3d_x3d)
#endif
