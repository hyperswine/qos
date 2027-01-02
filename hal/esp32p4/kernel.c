/* kernel.c -- a QOS kernel's board hooks on the ESP32-P4, and its network.
 *
 * Intent: the same server kernel as the Spectre-SPU's (the program is the
 * kernel's program, its Os.* primitives are hal/os/os.c), on this board:
 * the console is UART0, time is SYSTIMER, and connections come over the
 * C6's Wi-Fi through hal/net/net.c instead of over a UART link.
 *
 * By default hal_wfi and Os.poll service the link. With P4_NET_CORE the
 * second CPU polls it and handles socket requests; with P4_SMP it is the
 * runtime's second hart and everything below is behind one kernel lock. In both cases timer and
 * wake hooks the runtime arms do nothing here. An actor waiting on a
 * descriptor is woken through the runtime's interrupt path all the same:
 * see hal_irq_claim below.
 *
 * ADC1 supplies startup entropy. Wall time is optional unicast SNTP. With
 * P4_MDNS_NAME the board answers to NAME.local and advertises the
 * program's HTTP port (P4_MDNS_PORT) to the local network.
 */
#include "fpr.h"
#include "../net/net.h"
#include "../os/csprng.h"
#include "../os/osnet.h"
#include "p4.h"
#include "store.h"
#include "wifi.h"
#include "wifi_secret.h"

extern char _heap_start[], _heap_end[], _memory_bytes[];
/* the descriptor watcher of hal/os/os.c (built with OS_WATCHER) */
sw os_watch_claim(void);
void os_watch_ack(uw source);

static void say(const char *text) { while (*text) hal_putc(*text++); }
static void dotted(uint32_t a) {
  for (int part = 3; part >= 0; part--) { p4_dec((a >> (8 * part)) & 255); if (part) p4_putc('.'); }
}

/* ---- the network ----------------------------------------------------------- */
static int net_started, announced;
static uint64_t retry_at, joining_since;
/* The C6 reports a join that failed (wrong passphrase, no such network)
 * within its own scan and handshake timeouts, a few seconds; a join here
 * took 4.9 s. A minute with no word either way is a C6 that will not say:
 * the link is started again. */
enum { JOIN_SILENCE_US = 60000000 };

static void frame(const uint8_t *p, uint32_t n) {
  csprng_stir((uint32_t)hal_mtime() + n);
  net_input(p, n);
}
#ifdef P4_NET_CORE
/* Set by the worker for as long as it is inside wifi_start, whose requests
 * to the C6 each wait up to 10 s. The scheduler core's p4_call reads it:
 * a worker that is reconnecting is slow, not stalled. The worker answers
 * socket calls from inside those waits (p4_waiting, network-worker.inc),
 * so nothing may reach the bus meanwhile: a frame is refused as busy and
 * TCP sends it again once the link is back. */
static unsigned reconnecting;
static int send(const uint8_t *p, uint32_t n) {
  return __atomic_load_n(&reconnecting, __ATOMIC_RELAXED) ? 0 : wifi_send(p, n);
}
#else
static int send(const uint8_t *p, uint32_t n) { return wifi_send(p, n); }
#endif
static uint32_t now_ms(void) { return (uint32_t)(p4_now_us() / 1000); }
#ifdef P4_NET_CORE
#include "net-pool.h"
#else
static void *take(uint32_t n) { return buddy_alloc(n); }
static void give(void *p) { buddy_free(p); }
#endif
static uint32_t dice(void) {
  uint32_t v = 0;
  /* before a seed there is nothing better than the clock; net.c asks only
   * for port and sequence numbers */
  if (!csprng_read((uint8_t *)&v, sizeof v)) v = (uint32_t)hal_mtime() * 2654435761u;
  return v;
}

#ifdef P4_ACCEPT_RESERVE_KIB
/* Intent: say no before the heap runs out. A program's session costs far
 * more than the stack's connection (an open Logbook page held about 3 MiB
 * of the 30 MiB heap here), and a page drawn with no memory left ends the
 * actor that was drawing it. So with less than the reserve free, a new
 * connection is answered here, in HTTP because what this board serves is
 * pages, and closed (hal/net/net.h, refuse). The pages already open keep
 * what is left. The reserve is the builder's to measure for the program:
 * the least free memory seen with the wanted pages open and all of them
 * changing at once (SERVER_CFLAGS=-DP4_STATS prints it as low_kib). */
_Static_assert(P4_ACCEPT_RESERVE_KIB > 0, "positive P4_ACCEPT_RESERVE_KIB required");
static const uint8_t *refuse(uint32_t *n) {
  static const char reply[] =
    "HTTP/1.1 503 Service Unavailable\r\nRetry-After: 5\r\nConnection: close\r\n"
    "Content-Type: text/plain; charset=utf-8\r\nContent-Length: 88\r\n\r\n"
    "This board has no memory free for another page. Close a page, or try again in a moment.\n";
  _Static_assert(sizeof reply - 1 == 132 + 88, "Content-Length must be the body's length");
  if (buddy_free_bytes() >> 10 >= (uintptr_t)P4_ACCEPT_RESERVE_KIB) return 0;
  *n = sizeof reply - 1;
  return (const uint8_t *)reply;
}
/* said here and not where it happens: nothing logs in the packet path */
static void report_refused(void) {
  static uint32_t told, at;
  if (net_stats.refused_full == told || (at && now_ms() - at < 10000)) return;
  say("P4 network: "); p4_dec(net_stats.refused_full - told);
  say(" connections refused with under " ); p4_dec(P4_ACCEPT_RESERVE_KIB); say(" KiB free (P4_ACCEPT_RESERVE_KIB); ");
  p4_dec((uint32_t)(buddy_free_bytes() >> 10)); say(" KiB free now\n");
  told = net_stats.refused_full;
  at = now_ms() | 1;
}
#endif

static void join(void) {
  static const uint8_t ssid[] = WIFI_SSID_BYTES, pass[] = WIFI_PASSWORD_BYTES;
#ifdef P4_NET_CORE
  __atomic_store_n(&reconnecting, 1, __ATOMIC_RELEASE);
#endif
  int failed = wifi_start(ssid, sizeof ssid, pass, sizeof pass);
#ifdef P4_NET_CORE
  __atomic_store_n(&reconnecting, 0, __ATOMIC_RELEASE);
#endif
  if (failed) {
    say("P4 network: the Wi-Fi did not start; trying again in 10 s\n");
    retry_at = p4_now_us() + 10000000;
    return;
  }
  retry_at = 0;
  joining_since = p4_now_us();
  if (!net_started) {
    net_start(wifi_mac());
    net_started = 1;
  }
}

/* This may erase flash. Never call from the link worker or an interrupt. */
static void service_storage(void) {
#ifdef P4_PERSIST
  /* files changed and never synced reach the flash from here */
  static int told;
  if (p4_writeback(now_ms()) && !told) { told = 1; say("P4 files: a save to flash failed; changes since the last save are in memory only\n"); }
#endif
}

/* Reconnecting involves synchronous RPCs. Keep it outside receive turns. */
static void service_reconnect(void) {
  if (retry_at && p4_now_us() >= retry_at) join();
}

#ifdef P4_STATS
#include "hosted.h"
/* One snapshot after a quiet interval. Do not log in the packet path. */
static void report_gap(void) {
  static uint32_t last, gap, seen, changed, printed, low = ~0u;
  uint32_t now = (uint32_t)p4_now_us();
  /* the least free heap since the last line: what a burst of pages took */
  uint32_t free_kib = (uint32_t)(buddy_free_bytes() >> 10);
  if (free_kib < low) low = free_kib;
  if (last && now - last > gap) gap = now - last;
  last = now;
  if (seen != net_stats.tcp_in) { seen = net_stats.tcp_in; changed = now; }
  if (seen == printed || now - changed < 750000) return;
  printed = seen;
#define FIELD(key, v) do { say(" " key "="); p4_dec(v); } while (0)
  say("P4 stats");
  FIELD("gap_us", gap); FIELD("syn", net_stats.syn_in); FIELD("dup", net_stats.syn_repeat);
  FIELD("open", net_stats.accepted); FIELD("resend", net_stats.resent);
  FIELD("oom", net_stats.refused_memory); FIELD("busy", net_stats.send_busy);
  FIELD("resync", hosted_stats.resyncs); FIELD("full", net_stats.refused_full);
  FIELD("free_kib", free_kib); FIELD("low_kib", low); say("\n");
  low = ~0u;
#undef FIELD
  gap = last = 0;
}
#endif

static void service_link(void) {
  if (retry_at) return;
#ifdef P4_STATS
  report_gap();
#endif
  if (wifi_poll(frame) < 0 || wifi_state() == WIFI_DOWN) {
    say("P4 network: the Wi-Fi link is gone (reason ");
    p4_dec(wifi_reason());
    say("); joining again in 10 s\n");
    if (net_started) net_link_down();
    announced = 0;
    retry_at = p4_now_us() + 10000000;
    return;
  }
  if (wifi_state() != WIFI_UP) {
    if (p4_now_us() - joining_since > JOIN_SILENCE_US) {
      say("P4 network: the C6 has not said in a minute whether it joined; starting the link again\n");
      retry_at = p4_now_us();
    }
    return;
  }
  net_tick();
#ifdef P4_ACCEPT_RESERVE_KIB
  report_refused();
#endif
  static int synced;
  uint64_t utc = net_epoch_ms();
  if (utc && !synced) {
    synced=1; say("P4 SNTP: Unix seconds "); p4_dec((uint32_t)(utc/1000)); say("\n");
  }
  if (!announced && net_address()) {
    announced = 1;
    say("P4 network: address "); dotted(net_address()); say(" gateway "); dotted(net_gateway()); say("\n");
  }
}
void osnet_poll(void) {
  service_storage();
#ifndef P4_NET_CORE
  service_reconnect();
  service_link();
#endif
}

#ifdef P4_SMP
/* ---- one kernel, two harts --------------------------------------------------
 * hal/os/os.c, hal/net/net.c and the Wi-Fi link were written for one hart.
 * With two, whoever is in them holds this lock: a program's Os.* call
 * (os.c wraps each), or a scheduler servicing the link or the watcher.
 * The owner is the hart's number plus one. No interrupts here, so a hart's
 * scheduler never runs inside that hart's own kernel call; if it finds
 * itself the owner, an actor died inside one (a panic in a primitive), and
 * the scheduler takes the lock over rather than stop the board. */
static unsigned kernel_owner;
static unsigned kernel_me(void) {
  uint32_t hart;
  __asm__ volatile("csrr %0, mhartid" : "=r"(hart));
  return hart + 1;
}
static void scheduler_progress(void);
void os_kernel_enter(void) {
  unsigned me = kernel_me(), free = 0;
  /* A hart that is running actors back to back passes no scheduler hook
   * the board sees, but its actors call in here: that is its progress. */
  scheduler_progress();
  while (!__atomic_compare_exchange_n(&kernel_owner, &free, me, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) free = 0;
}
void os_kernel_leave(void) { __atomic_store_n(&kernel_owner, 0, __ATOMIC_RELEASE); }
/* for a scheduler: never waits, so an idle hart does not queue behind a
 * long kernel call on the other */
static int kernel_try(void) {
  unsigned me = kernel_me(), free = 0;
  if (__atomic_load_n(&kernel_owner, __ATOMIC_RELAXED) == me) {
    say("P4: a kernel call ended in a panic; its lock is taken over\n");
    return 1;
  }
  return __atomic_compare_exchange_n(&kernel_owner, &free, me, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}
#else
static int kernel_try(void) { return 1; }
static void os_kernel_leave(void) {}
#endif
uint64_t osnet_epoch_ms(void) { return net_epoch_ms(); }
int osnet_random(uint8_t *out, uint32_t n) { return csprng_read(out, n); }
int osnet_trace(void) { return wifi_state(); }

#ifdef P4_TWO_CORES
#ifdef P4_MANAGER
#include "lp/service.inc"
#endif
#include "core1.inc"
#ifdef P4_NET_CORE
#include "network-worker.inc"
#endif
#endif

/* ---- what the runtime asks of a board --------------------------------------- */
void p4_main(uint32_t memory_bytes, p4_io service) {
#ifdef P4_PERSIST
  if ((uintptr_t)service < 0x4ff10000 || (uintptr_t)service >= 0x4ff20000) {
    say("P4 STOP: persistent kernel requires flash boot\n");
    return;
  }
#ifdef P4_SMP
  flash_service = service;
  p4_bind(flash_alone); /* core1.inc: the other hart is held for each operation */
#else
  p4_bind(service);
#endif
#else
  (void)service;
#endif
  p4_clock_init();
  say("\nQOS on ESP32-P4: memory "); p4_dec(memory_bytes >> 20); say(" MiB, heap "); p4_dec((uint32_t)(_heap_end - _heap_start) >> 10); say(" KiB\n");
  if (memory_bytes != (uint32_t)(uintptr_t)_memory_bytes) {
    say("P4 STOP: this kernel was linked for "); p4_dec((uint32_t)(uintptr_t)_memory_bytes >> 20); say(" MiB of PSRAM\n");
    return;
  }
  if (!p4_seed()) { say("P4 STOP: ADC entropy check failed\n"); return; }
  say("P4 entropy: SAR ADC seed ready\n");
#ifdef P4_SNTP_SERVER
  net_time_server(P4_SNTP_SERVER);
#endif
#ifdef P4_ACCEPT_RESERVE_KIB
  static const net_host_t host = {send, now_ms, take, give, dice, refuse};
#else
  static const net_host_t host = {send, now_ms, take, give, dice};
#endif
  net_init(&host);
#ifdef P4_MDNS_NAME
  /* NAME.local and an HTTP service of that name (hal/net/mdns.inc) */
  if (!net_mdns(P4_MDNS_NAME, P4_MDNS_PORT)) { say("P4 STOP: P4_MDNS_NAME must be one DNS label of 1 to 63 bytes\n"); return; }
  say("P4 mDNS: " P4_MDNS_NAME ".local, _http._tcp port "); p4_dec(P4_MDNS_PORT); say("\n");
#endif
#ifdef P4_SMP
  join();
#endif
#ifdef P4_TWO_CORES
#ifdef P4_MANAGER
  if (!monitor_start()) { say("P4 STOP: LP startup failed\n"); return; }
  say("P4 LP timer ticks per sample "); p4_dec(LP_BOX[2]); say("\n");
#endif
  if (!launch_worker()) {
    say("P4 STOP: worker did not qualify\n");
    return;
  }
#ifdef P4_MANAGER_TEST
  if (!lp_selftest()) { say("P4 STOP: LP test failed\n"); return; }
#endif
#else
  join();
#endif
  fpr_rt_init();
  fpr_hart_main(0);
  hal_poweroff(0);
}

void hal_putc(char c) {
  if (c == '\n') p4_putc('\r');
  p4_putc(c);
}
/* The program ended: give the last answers two seconds to leave, then stop. */
void hal_poweroff(int code) {
  say("P4 STOP: the program ended with "); p4_dec((uint32_t)code); say("\n");
  uint64_t end = p4_now_us() + 2000000;
  while (p4_now_us() < end) osnet_poll();
  for (;;) __asm__ volatile("wfi");
}
uint64_t hal_mtime(void) { return p4_now_us() * 10; } /* the runtime's 10 MHz timebase */
void hal_timer_arm(uw hart, uint64_t delta) { (void)hart; (void)delta; }
void hal_timer_park(uw hart) { (void)hart; }
void hal_ipi_send(uw hart) { (void)hart; }
void hal_ipi_clear(uw hart) { (void)hart; }
void hal_wfi_enable(void) {}
static void scheduler_progress(void) {
#ifdef P4_MANAGER
#ifdef P4_SMP
  lp_beat(kernel_me() - 1); /* each hart's scheduler is one heartbeat */
  if (kernel_me() == 1) lp_report();
#else
  lp_beat(0);
  lp_report();
#endif
#endif
}
void hal_wfi(void) {
  scheduler_progress();
  if (!kernel_try()) return;
  osnet_poll();
  os_kernel_leave();
}
/* No device raises an interrupt here. The one source of "interrupts" is
 * the descriptor watcher of hal/os/os.c: the scheduler asks on every pass,
 * and a watcher with a ready descriptor answers as a device would. */
void hal_irq_open(uw source) { (void)source; }
sw hal_irq_claim(void) {
  scheduler_progress();
  if (!kernel_try()) return 0; /* the other hart is in the kernel: ask again next pass */
#ifdef P4_SMP
  /* With two harts both can be busy for a whole render, and then nobody
   * is idle to move the link. The hart that takes interrupts also serves
   * it between actors, at most once a millisecond. */
  static uint64_t served;
  uint64_t now = p4_now_us();
  if (now - served >= 1000) { served = now; osnet_poll(); }
#endif
  sw source = os_watch_claim();
  os_kernel_leave();
  return source;
}
void hal_irq_ack(uw source) { os_watch_ack(source); }
