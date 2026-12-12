/* nonet.c -- stub network primitives for NIC-less boards (Spectre).
 *
 * Intent:
 *   Provide the `netPoll`, `netRead`, `netWrite`, and `netClose` FP-RISC
 *   globals on boards without a NIC so QOS's network service (std/net.fpr)
 *   gets the same `"net: NIC absent"` actor failure as QEMU virt without a
 *   NIC, letting System.qa report the network offline instead of panicking.
 *   `device "net"` names this plain (classless) entry; hal/net_actor_bridge.c
 *   is linked beside it to own the network-owner and frame primitives.
 */
#include "fpr.h"

#define ABSENT1(sym) static V sym##_h(V a) { (void)a; fpr_actor_fail("net: NIC absent"); return 0; } FPR_FN(fpr_g_##sym, sym##_h, 1);
#define ABSENT2(sym) static V sym##_h(V a, V b) { (void)a; (void)b; fpr_actor_fail("net: NIC absent"); return 0; } FPR_FN(fpr_g_##sym, sym##_h, 2);
#define ABSENT3(sym) static V sym##_h(V a, V b, V c) { (void)a; (void)b; (void)c; fpr_actor_fail("net: NIC absent"); return 0; } FPR_FN(fpr_g_##sym, sym##_h, 3);

ABSENT1(netPoll)
ABSENT1(netRead)
ABSENT2(netWrite)
ABSENT1(netClose)

void nonet_setup(void) {}
