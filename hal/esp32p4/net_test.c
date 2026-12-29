/* net_test.c -- a RAM-loaded check of the whole bare-metal network path:
 * join the Wi-Fi network (as wifi_test.c), get an address by DHCP, then
 * for a fixed time answer ping and serve HTTP on port 80: any request gets
 * BODY_BYTES of a known pattern, so a client can check every byte and time
 * the transfer. Prints the address, then the stack's counters.
 *
 * The allocator and the random numbers here are the test's own: a first-fit
 * arena, and a mix of the timer and the MAC address, which a peer could
 * guess. A kernel supplies both properly.
 */
#include "../net/net.h"
#include "../os/osnet.h"
#include "hosted.h"
#include "p4.h"
#include "wifi.h"
#include "wifi_secret.h"

#ifndef SERVE_SECONDS
#define SERVE_SECONDS 45u
#endif
#define BODY_BYTES 200000u

/* ---- what the stack asks of its host --------------------------------------- */
typedef struct block { uint32_t size, used; } block_t;
static _Alignas(8) uint8_t arena[22 * 1024]; /* two connections: what the 64 KiB load window leaves */
static int arena_ready;
static void *take(uint32_t n) {
  if (!arena_ready) { block_t *b = (block_t *)arena; b->size = sizeof arena - sizeof *b; b->used = 0; arena_ready = 1; }
  n = (n + 7u) & ~7u;
  for (uint32_t at = 0; at < sizeof arena;) {
    block_t *b = (block_t *)(arena + at);
    /* a free block swallows the free blocks after it */
    while (!b->used && at + sizeof *b + b->size < sizeof arena && !((block_t *)(arena + at + sizeof *b + b->size))->used)
      b->size += (uint32_t)sizeof *b + ((block_t *)(arena + at + sizeof *b + b->size))->size;
    if (!b->used && b->size >= n) {
      if (b->size >= n + sizeof *b + 8) {
        block_t *rest = (block_t *)(arena + at + sizeof *b + n);
        rest->size = b->size - n - (uint32_t)sizeof *b;
        rest->used = 0;
        b->size = n;
      }
      b->used = 1;
      return b + 1;
    }
    at += (uint32_t)sizeof *b + b->size;
  }
  return 0;
}
static void give(void *p) { ((block_t *)p - 1)->used = 0; }
static uint32_t now_ms(void) { return (uint32_t)(p4_now_us() / 1000); }
static uint32_t mix;
static uint32_t dice(void) {
  mix ^= (uint32_t)p4_now_us();
  mix ^= mix << 13; mix ^= mix >> 17; mix ^= mix << 5;
  return mix;
}
void osnet_poll(void) {}
uint64_t osnet_epoch_ms(void) { return 0; }
int osnet_random(uint8_t *o, uint32_t n) { (void)o; (void)n; return -1; }
int osnet_trace(void) { return 0; }

static uint32_t beacons, answers;
static uint32_t kinds[6]; /* frames seen: ARP, UDP, TCP, ICMP, other IPv4, not IPv4 */
static void frame(const uint8_t *p, uint32_t n) {
  if (n >= 42 && p[12] == 8 && p[13] == 6 && p[21] == 2 && p[0] == wifi_mac()[0] && p[5] == wifi_mac()[5]) answers++;
  if (n >= 34) kinds[p[12] == 8 && p[13] == 6 ? 0 : p[12] != 8 || p[13] ? 5 : p[23] == 17 ? 1 : p[23] == 6 ? 2 : p[23] == 1 ? 3 : 4]++;
  mix += (uint32_t)p4_now_us() + n; net_input(p, n); }
static int send(const uint8_t *p, uint32_t n) { return wifi_send(p, n); }

static void dotted(uint32_t a) {
  for (int part = 3; part >= 0; part--) { p4_dec((a >> (8 * part)) & 255); if (part) p4_putc('.'); }
}

/* one HTTP exchange at a time is enough for a check */
static int conn = -1, headers_done;
static uint32_t body_sent, matched, served;
static uint64_t served_us;
static uint8_t pattern(uint32_t i) { return (uint8_t)('a' + i % 26); }

static void serve(void) {
  static const char head[] = "HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 200000\r\nConnection: close\r\n\r\n";
  static uint64_t began;
  if (conn < 0) {
    char who[20];
    conn = osnet_accept(80, who, sizeof who);
    if (conn < 0) return;
    headers_done = 0; matched = 0; body_sent = 0;
    began = p4_now_us();
  }
  if (!headers_done) {
    uint8_t b[128];
    int n = osnet_read(conn, b, sizeof b);
    if (n < 0) { osnet_close(conn); conn = -1; return; }
    for (int i = 0; i < n && matched < 4; i++) matched = b[i] == "\r\n\r\n"[matched] ? matched + 1 : (b[i] == '\r' ? 1 : 0);
    if (matched < 4) return;
    if (osnet_write(conn, (const uint8_t *)head, sizeof head - 1) != (int)(sizeof head - 1)) { osnet_close(conn); conn = -1; return; }
    headers_done = 1;
  }
  while (body_sent < BODY_BYTES) {
    uint8_t b[512];
    uint32_t k = BODY_BYTES - body_sent < sizeof b ? BODY_BYTES - body_sent : (uint32_t)sizeof b;
    for (uint32_t i = 0; i < k; i++) b[i] = pattern(body_sent + i);
    int w = osnet_write(conn, b, k);
    if (w < 0) { osnet_close(conn); conn = -1; return; }
    body_sent += (uint32_t)w;
    if ((uint32_t)w < k) return;
  }
  osnet_close(conn);
  conn = -1;
  served++;
  served_us += p4_now_us() - began;
}

void p4_main(void) {
  static const uint8_t ssid[] = WIFI_SSID_BYTES, pass[] = WIFI_PASSWORD_BYTES;
  p4_clock_init();
  p4_puts("\nP4 NET test\n");
  if (wifi_start(ssid, sizeof ssid, pass, sizeof pass)) { p4_puts("P4 NET FAIL: wifi\n"); return; }
  for (int i = 0; i < 6; i++) mix = mix * 31 + wifi_mac()[i];
  net_host_t host = {send, now_ms, take, give, dice};
  net_init(&host);
  net_start(wifi_mac());
  const char *why = "";
  uint64_t t0 = p4_now_us(), end = t0 + 30000000;
  int announced = 0, listening = 0;
  while (p4_now_us() < end) {
    if (wifi_poll(frame) < 0) { p4_puts("P4 NET FAIL: link\n"); return; }
    if (wifi_state() == WIFI_DOWN) { p4_puts("P4 NET FAIL: join refused, reason "); p4_dec(wifi_reason()); p4_puts("\n"); return; }
    if (wifi_state() != WIFI_UP) continue;
    net_tick();
#ifdef BEACON
    /* a debugging aid: a UDP broadcast any machine on the network can hear without privileges */
    { static uint64_t next; if (p4_now_us() > next) { next = p4_now_us() + 1000000;
      /* an ARP probe for a machine known to be on the network: it answers us directly */
      static uint8_t f[42];
      static const uint8_t target[4] = {BEACON};
      for (int i = 0; i < 6; i++) { f[i] = 255; f[6 + i] = wifi_mac()[i]; f[22 + i] = wifi_mac()[i]; }
      f[12] = 8; f[13] = 6; f[15] = 1; f[16] = 8; f[18] = 6; f[19] = 4; f[21] = 1;
      for (int i = 0; i < 4; i++) f[38 + i] = target[i];
      beacons += wifi_send(f, sizeof f) > 0; } }
#endif
    if (!announced && net_address()) {
      announced = 1;
      p4_puts("P4 NET address "); dotted(net_address()); p4_puts(" gateway "); dotted(net_gateway());
      p4_puts(" after ms "); p4_dec((uint32_t)((p4_now_us() - t0) / 1000)); p4_puts("\n");
      if (!listening) { listening = !osnet_listen(80, &why); }
      end = p4_now_us() + (uint64_t)SERVE_SECONDS * 1000000;
    }
    if (announced) serve();
  }
#define SHOW(name) p4_puts(" " #name " "); p4_dec(net_stats.name)
  if (!announced) {
    p4_puts("P4 NET state "); p4_dec((uint32_t)wifi_state()); SHOW(frames_in); SHOW(frames_out); SHOW(send_busy); SHOW(bad_checksum); SHOW(dhcp_in); SHOW(not_for_us); SHOW(arp_in);
    p4_puts(" beacons "); p4_dec(beacons); p4_puts(" answers "); p4_dec(answers);
    p4_puts(" kinds"); for (int i = 0; i < 6; i++) { p4_putc(' '); p4_dec(kinds[i]); }
    p4_puts(" link in "); p4_dec(hosted_stats.frames_in); p4_puts(" out "); p4_dec(hosted_stats.frames_out);
    p4_puts(" no_credit "); p4_dec(hosted_stats.no_credit); p4_puts(" resyncs "); p4_dec(hosted_stats.resyncs);
    p4_puts("\nP4 NET FAIL: no address\n");
    return;
  }
  p4_puts("P4 NET served "); p4_dec(served); p4_puts(" in ms "); p4_dec((uint32_t)(served_us / 1000)); p4_puts("\nP4 NET");
  SHOW(frames_in); SHOW(frames_out); SHOW(send_busy); SHOW(bad_checksum); SHOW(fragments); SHOW(pings);
  SHOW(tcp_in); SHOW(tcp_out); SHOW(resent); SHOW(resets_out); SHOW(refused_memory); SHOW(accepted);
  p4_puts("\nP4 NET link no_credit "); p4_dec(hosted_stats.no_credit); p4_puts(" resyncs "); p4_dec(hosted_stats.resyncs);
  p4_puts("\nP4 NET DONE\n");
}
