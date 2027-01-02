/* tests/net.c -- host test of hal/net/net.c against a scripted peer.
 * cc -fsanitize=address,undefined -Ihal/net -Ihal/os tests/net.c hal/net/net.c -o /tmp/net && /tmp/net
 * The peer here builds its own frames and checksums, so a mistake in
 * net.c's is not hidden by the same mistake in the test. Covered: DHCP
 * (discover, request, bind), ARP, ping, a TCP connection end to end (open,
 * data both ways across several segments, a lost segment resent, the
 * program closing first, the peer closing first), a segment for nobody
 * (RST), a full receive window, memory running out on a SYN, a host that
 * refuses connections in its own words, and the mDNS responder
 * (announcements, each kind of question, malformed names).
 */
#include "net.h"
#include "osnet.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* ---- the host under the stack ---------------------------------------------- */
static uint32_t now, drop_next, busy_next, allocs_left = 1000000, live;
static uint8_t sent[64][1514];
static uint32_t sent_n[64], sent_count;
static int send_frame(const uint8_t *f, uint32_t n) {
  if (busy_next) { busy_next--; return 0; } /* the link has no room now */
  if (drop_next) { drop_next--; return 1; } /* lost on the wire */
  if (sent_count < 64) { memcpy(sent[sent_count], f, n); sent_n[sent_count++] = n; }
  return 1;
}
static uint32_t clock_ms(void) { return now; }
static void *take(uint32_t n) { if (!allocs_left) return 0; allocs_left--; live++; return malloc(n); }
static void give(void *p) { live--; free(p); }
static uint32_t dice(void) { static uint32_t x = 0x1234567; x = x * 1664525 + 1013904223; return x; }
static int full; /* the host has no room for another connection */
static const char sorry[] = "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\nContent-Length: 5\r\n\r\nfull\n";
static uint8_t lengthy[600]; /* full == 2: a reply longer than a small peer's segment */
static const uint8_t *refuse(uint32_t *n) {
  if (full == 2) { *n = sizeof lengthy; return lengthy; }
  *n = sizeof sorry - 1;
  return full ? (const uint8_t *)sorry : 0;
}
void osnet_poll(void) {}
uint64_t osnet_epoch_ms(void) { return 0; }
int osnet_random(uint8_t *o, uint32_t n) { (void)o; (void)n; return 0; }
int osnet_trace(void) { return 0; }

/* ---- the peer -------------------------------------------------------------- */
static const uint8_t my_mac[6] = {2, 0, 0, 0, 0, 9}, peer_mac[6] = {2, 0, 0, 0, 0, 1};
#define MY_IP 0xc0a80132u   /* 192.168.1.50 */
#define PEER_IP 0xc0a80101u
static uint16_t csum(const uint8_t *p, uint32_t n, uint32_t acc) {
  for (uint32_t i = 0; i < n; i++) acc += (i & 1) ? p[i] : (uint32_t)p[i] << 8;
  while (acc >> 16) acc = (acc & 0xffff) + (acc >> 16);
  return (uint16_t)~acc;
}
static void be16(uint8_t *p, uint32_t v) { p[0] = v >> 8; p[1] = v; }
static void be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static uint32_t g16(const uint8_t *p) { return p[0] << 8 | p[1]; }
static uint32_t g32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static void ip_in(uint32_t from, uint32_t to, uint8_t proto, const uint8_t *payload, uint32_t n, const uint8_t *dst_mac) {
  uint8_t f[1514] = {0};
  memcpy(f, dst_mac, 6); memcpy(f + 6, peer_mac, 6); be16(f + 12, 0x0800);
  uint8_t *h = f + 14;
  h[0] = 0x45; be16(h + 2, 20 + n); h[8] = 64; h[9] = proto; be32(h + 12, from); be32(h + 16, to);
  be16(h + 10, csum(h, 20, 0));
  memcpy(h + 20, payload, n);
  net_input(f, 34 + n);
}

static void tcp_in(uint16_t sport, uint16_t dport, uint32_t seq, uint32_t ack, uint8_t flags, uint32_t window, const uint8_t *data, uint32_t n, int with_mss) {
  uint8_t t[1500] = {0};
  uint32_t header = with_mss ? 24 : 20;
  be16(t, sport); be16(t + 2, dport); be32(t + 4, seq); be32(t + 8, ack);
  t[12] = header / 4 << 4; t[13] = flags; be16(t + 14, window);
  if (with_mss) { t[20] = 2; t[21] = 4; be16(t + 22, 1460); }
  if (n) memcpy(t + header, data, n);
  uint8_t ps[12]; be32(ps, PEER_IP); be32(ps + 4, MY_IP); ps[8] = 0; ps[9] = 6; be16(ps + 10, header + n);
  uint32_t acc = 0;
  for (int i = 0; i < 12; i += 2) acc += g16(ps + i);
  be16(t + 16, csum(t, header + n, acc));
  ip_in(PEER_IP, MY_IP, 6, t, header + n, my_mac);
}

/* the last TCP segment the stack sent, checked for a right checksum */
typedef struct { uint32_t seq, ack, window, len; uint8_t flags; const uint8_t *data; int ok; } seg_t;
static seg_t seg_at(uint32_t i) {
  seg_t s = {0};
  if (i >= sent_count || g16(sent[i] + 12) != 0x0800 || sent[i][23] != 6) return s;
  const uint8_t *h = sent[i] + 14, *t = h + 20;
  uint32_t total = g16(h + 2) - 20, header = (t[12] >> 4) * 4;
  uint32_t acc = g16(h + 12) + g16(h + 14) + g16(h + 16) + g16(h + 18) + 6 + total;
  s.ok = csum(h, 20, 0) == 0 && csum(t, total, acc) == 0 && sent_n[i] == 34 + total;
  s.seq = g32(t + 4); s.ack = g32(t + 8); s.flags = t[13]; s.window = g16(t + 14);
  s.len = total - header; s.data = t + header;
  return s;
}
static seg_t last_seg(void) { return seg_at(sent_count ? sent_count - 1 : 0); }
static void clear(void) { sent_count = 0; }

static void dhcp_reply(int type, uint32_t xid) {
  uint8_t u[8 + 300] = {0}, *b = u + 8;
  be16(u, 67); be16(u + 2, 68); be16(u + 4, sizeof u);
  b[0] = 2; b[1] = 1; b[2] = 6; be32(b + 4, xid); be32(b + 16, MY_IP); memcpy(b + 28, my_mac, 6); be32(b + 236, 0x63825363);
  uint8_t *o = b + 240;
  *o++ = 53; *o++ = 1; *o++ = type;
  *o++ = 54; *o++ = 4; be32(o, PEER_IP); o += 4;
  *o++ = 51; *o++ = 4; be32(o, 3600); o += 4;
  *o++ = 1; *o++ = 4; be32(o, 0xffffff00); o += 4;
  *o++ = 3; *o++ = 4; be32(o, PEER_IP); o += 4;
  *o++ = 255;
  static const uint8_t all[6] = {255, 255, 255, 255, 255, 255};
  ip_in(PEER_IP, 0xffffffff, 17, u, sizeof u, all);
}

/* ---- mDNS: the peer's own reader and question writer ------------------------ */
static const uint8_t group_mac[6] = {1, 0, 0x5e, 0, 0, 0xfb};
#define GROUP_IP 0xe00000fbu
/* a dotted name as labels, ending in the root */
static uint32_t put_name(uint8_t *w, const char *dotted) {
  uint32_t n = 0;
  while (*dotted) {
    uint32_t k = 0;
    while (dotted[k] && dotted[k] != '.') k++;
    w[n++] = (uint8_t)k; memcpy(w + n, dotted, k); n += k;
    dotted += k; if (*dotted == '.') dotted++;
  }
  w[n++] = 0;
  return n;
}
/* a UDP datagram to port 5353 carrying `body` (a whole DNS message) */
static void mdns_in(uint32_t to, const uint8_t *dst_mac, uint16_t sport, const uint8_t *body, uint32_t n) {
  uint8_t u[600];
  be16(u, sport); be16(u + 2, 5353); be16(u + 4, 8 + n); be16(u + 6, 0);
  memcpy(u + 8, body, n);
  ip_in(PEER_IP, to, 17, u, 8 + n, dst_mac);
}
static void ask(uint32_t to, const uint8_t *dst_mac, uint16_t sport, uint16_t id, const char *name, uint16_t type, uint16_t class) {
  uint8_t m[300] = {0};
  be16(m, id); be16(m + 4, 1);
  uint32_t n = 12 + put_name(m + 12, name);
  be16(m + n, type); be16(m + n + 2, class);
  mdns_in(to, dst_mac, sport, m, n + 4);
}
/* What one sent frame holds, read the way a resolver would: which record
 * types are in the answer and the additional sections, and the values
 * that matter. The names are written out plainly by the stack, so a name
 * is skipped label by label. */
typedef struct { int udp, ttl_ip, ok; uint32_t to, id, qd, an, ar, answer_types, extra_types, a, port, ttl_a; uint16_t dport; char owner_a[80], target[80]; } reply_t;
static uint32_t skip_name(const uint8_t *m, uint32_t at, char *into) {
  uint32_t k = 0;
  while (m[at]) { if (into) { memcpy(into + k, m + at + 1, m[at]); k += m[at]; into[k++] = '.'; } at += 1 + m[at]; }
  if (into) into[k ? k - 1 : 0] = 0;
  return at + 1;
}
static uint32_t type_bit(uint32_t type) { return type == 1 ? 1u : type == 12 ? 2u : type == 16 ? 4u : type == 33 ? 8u : type == 47 ? 16u : 32u; }
static reply_t reply_at(uint32_t i) {
  reply_t r = {0};
  const uint8_t *f = sent[i], *h = f + 14, *u = h + 20, *m = u + 8;
  r.udp = h[9] == 17 && g16(u) == 5353;
  if (!r.udp) return r;
  r.ttl_ip = h[8]; r.to = g32(h + 16); r.dport = (uint16_t)g16(u + 2);
  uint8_t pseudo[12];
  memcpy(pseudo, h + 12, 8); pseudo[8] = 0; pseudo[9] = 17; be16(pseudo + 10, g16(u + 4));
  uint32_t acc = 0;
  for (int k = 0; k < 12; k += 2) acc += g16(pseudo + k);
  r.ok = csum(u, g16(u + 4), acc) == 0 && csum(h, 20, 0) == 0 && sent_n[i] == 14 + g16(h + 2) && (g16(m + 2) & 0x8400) == 0x8400;
  r.id = g16(m); r.qd = g16(m + 4); r.an = g16(m + 6); r.ar = g16(m + 10);
  uint32_t at = 12;
  for (uint32_t q = 0; q < r.qd; q++) at = skip_name(m, at, 0) + 4;
  for (uint32_t k = 0; k < r.an + r.ar; k++) {
    char owner[80];
    at = skip_name(m, at, owner);
    uint32_t type = g16(m + at), ttl = g32(m + at + 4), len = g16(m + at + 8);
    const uint8_t *d = m + at + 10;
    if (k < r.an) r.answer_types |= type_bit(type); else r.extra_types |= type_bit(type);
    if (type == 1 && len == 4) { r.a = g32(d); r.ttl_a = ttl; strcpy(r.owner_a, owner); }
    if (type == 33) { r.port = g16(d + 4); skip_name(d, 6, r.target); }
    at += 10 + len;
  }
  if (at != g16(u + 4) - 8) r.ok = 0;
  return r;
}
enum { T_A = 1, T_PTR = 2, T_TXT = 4, T_SRV = 8, T_NSEC = 16 };

int main(void) {
  net_host_t h = {send_frame, clock_ms, take, give, dice, refuse};
  net_init(&h);
  const char *why = "";
  CHECK(osnet_listen(80, &why) == 0);
  net_start(my_mac);

  /* DHCP */
  net_tick();
  CHECK(sent_count == 1 && sent[0][0] == 255 && sent[0][23] == 17);
  const uint8_t *b = sent[0] + 42;
  CHECK(b[0] == 1 && !memcmp(b + 28, my_mac, 6) && g32(b + 236) == 0x63825363 && b[240] == 53 && b[242] == 1);
  CHECK(csum(sent[0] + 14, 20, 0) == 0);
  uint32_t xid = g32(b + 4);
  CHECK(net_address() == 0);
  clear();
  dhcp_reply(2, xid ^ 1); /* someone else's exchange */
  CHECK(sent_count == 0);
  dhcp_reply(2, xid);
  CHECK(sent_count == 1 && sent[0][42 + 242] == 3);
  const uint8_t *o = sent[0] + 42 + 243;
  CHECK(o[0] == 50 && g32(o + 2) == MY_IP && o[6] == 54 && g32(o + 8) == PEER_IP);
  clear();
  dhcp_reply(5, xid);
  CHECK(net_address() == MY_IP && net_gateway() == PEER_IP);

  /* ARP */
  uint8_t arp[42] = {255, 255, 255, 255, 255, 255, 2, 0, 0, 0, 0, 1, 8, 6, 0, 1, 8, 0, 6, 4, 0, 1, 2, 0, 0, 0, 0, 1};
  be32(arp + 28, PEER_IP); be32(arp + 38, MY_IP);
  net_input(arp, 42);
  CHECK(sent_count == 1 && g16(sent[0] + 12) == 0x0806 && g16(sent[0] + 20) == 2 && !memcmp(sent[0] + 22, my_mac, 6) && g32(sent[0] + 28) == MY_IP && !memcmp(sent[0], peer_mac, 6));
  clear();
  be32(arp + 38, MY_IP + 1);
  net_input(arp, 42);
  CHECK(sent_count == 0);

  /* ping */
  uint8_t ping[40] = {8, 0, 0, 0, 0x12, 0x34, 0, 1};
  for (int i = 8; i < 40; i++) ping[i] = i;
  be16(ping + 2, csum(ping, 40, 0));
  ip_in(PEER_IP, MY_IP, 1, ping, 40, my_mac);
  CHECK(sent_count == 1 && sent[0][23] == 1 && sent[0][34] == 0 && csum(sent[0] + 34, 40, 0) == 0 && !memcmp(sent[0] + 42, ping + 8, 32));
  clear();

  /* a segment for a port nobody listens on */
  tcp_in(40000, 81, 1000, 0, 2, 65535, 0, 0, 1);
  CHECK(sent_count == 1 && (last_seg().flags & 4) && last_seg().ack == 1001 && last_seg().ok);
  clear();

  /* open */
  /* The listener registered before the link came up still owns port 80. */
  CHECK(osnet_listen(80, &why) == -1);
  tcp_in(40000, 80, 1000, 0, 2, 65535, 0, 0, 1);
  seg_t s = last_seg();
  CHECK(sent_count == 1 && s.ok && s.flags == 0x12 && s.ack == 1001 && s.window == NET_RX_WINDOW);
  uint32_t iss = s.seq;
  CHECK(!osnet_waiting(80));
  clear();
  now += 1000; net_tick(); /* its SYN-ACK was lost: it comes again */
  CHECK(sent_count == 1 && last_seg().flags == 0x12 && last_seg().seq == iss);
  clear();
  tcp_in(40000, 80, 1001, iss + 1, 0x10, 65535, 0, 0, 0);
  CHECK(osnet_waiting(80));
  char who[32];
  int id = osnet_accept(80, who, sizeof who);
  CHECK(id >= 0 && !strcmp(who, "192.168.1.1"));
  CHECK(osnet_accept(80, who, sizeof who) == -1);

  /* data in */
  uint8_t buf[8000];
  CHECK(osnet_read(id, buf, sizeof buf) == 0 && !osnet_readable(id));
  tcp_in(40000, 80, 1001, iss + 1, 0x18, 65535, (const uint8_t *)"GET / HTTP/1.0\r\n\r\n", 18, 0);
  s = last_seg();
  CHECK(s.ok && s.flags == 0x10 && s.ack == 1019 && s.window == NET_RX_WINDOW - 18);
  CHECK(osnet_readable(id) && osnet_read(id, buf, 5) == 5 && !memcmp(buf, "GET /", 5));
  CHECK(osnet_read(id, buf, sizeof buf) == 13 && osnet_read(id, buf, sizeof buf) == 0);
  /* the same bytes again (our ACK was lost): acknowledged, not delivered twice */
  clear();
  tcp_in(40000, 80, 1001, iss + 1, 0x18, 65535, (const uint8_t *)"GET / HTTP/1.0\r\n\r\n", 18, 0);
  CHECK(last_seg().ack == 1019 && osnet_read(id, buf, sizeof buf) == 0);
  /* bytes from the future: refused, the old ACK again */
  clear();
  tcp_in(40000, 80, 1500, iss + 1, 0x18, 65535, (const uint8_t *)"later", 5, 0);
  CHECK(last_seg().ack == 1019 && osnet_read(id, buf, sizeof buf) == 0);

  /* data out: more than a segment, and more than the buffer takes at once */
  uint8_t big[9000];
  for (unsigned i = 0; i < sizeof big; i++) big[i] = (uint8_t)(i * 7 + 3);
  clear();
  int w = osnet_write(id, big, sizeof big);
  CHECK(w == (int)NET_TX_BUFFER && !osnet_writable(id));
  /* its SYN-ACK was lost once, so it starts with one segment, not two */
  CHECK(sent_count == 1 && seg_at(0).len == 1460 && seg_at(0).seq == iss + 1 && seg_at(0).ok);
  CHECK(sent_count == 1 && !memcmp(seg_at(0).data, big, 1460));
  uint32_t done = NET_TX_BUFFER;
  /* the peer acknowledges what it gets; one segment is lost on the way */
  uint32_t got = 0, rounds = 0;
  uint8_t back[9000];
  drop_next = 0;
  while (got < sizeof big && rounds++ < 200) {
    uint32_t progressed = 0;
    for (uint32_t i = 0; i < sent_count; i++) {
      seg_t g = seg_at(i);
      CHECK(g.ok);
      if (g.len && g.seq == iss + 1 + got) { memcpy(back + got, g.data, g.len); got += g.len; progressed = 1; }
    }
    clear();
    if (rounds == 2) drop_next = 1;
    if (progressed) tcp_in(40000, 80, 1019, iss + 1 + got, 0x10, 65535, 0, 0, 0);
    else { now += 250; net_tick(); }
    if (done < sizeof big) done += (uint32_t)osnet_write(id, big + done, sizeof big - done);
  }
  CHECK(got == sizeof big && done == sizeof big && !memcmp(back, big, sizeof big));
  CHECK(net_stats.resent >= 1);

  /* the program closes first */
  clear();
  osnet_close(id);
  s = last_seg();
  CHECK(s.ok && (s.flags & 1) && s.seq == iss + 1 + sizeof big);
  CHECK(osnet_read(id, buf, 1) == -1); /* the number is the program's no longer */
  tcp_in(40000, 80, 1019, s.seq + 1, 0x10, 65535, 0, 0, 0);
  CHECK(live == 3); /* the tables and this connection, until the peer closes too */
  clear();
  tcp_in(40000, 80, 1019, s.seq + 1, 0x11, 65535, 0, 0, 0);
  CHECK(last_seg().flags == 0x10 && last_seg().ack == 1020);
  CHECK(live == 2);

  /* the peer closes first, with a full window on the way */
  tcp_in(40001, 80, 5000, 0, 2, 65535, 0, 0, 0);
  uint32_t iss2 = last_seg().seq;
  tcp_in(40001, 80, 5001, iss2 + 1, 0x10, 65535, 0, 0, 0);
  int id2 = osnet_accept(80, who, sizeof who);
  CHECK(id2 >= 0);
  uint32_t fed = 0;
  while (fed < NET_RX_WINDOW + 536) { /* no MSS named: 536 a segment */
    tcp_in(40001, 80, 5001 + fed, iss2 + 1, 0x10, 65535, big + fed, 536, 0);
    uint32_t acked = last_seg().ack - 5001;
    if (acked == fed) break; /* refused whole */
    fed = acked;
  }
  CHECK(fed == NET_RX_WINDOW && last_seg().window == 0);
  CHECK(osnet_read(id2, buf, sizeof buf) == (int)NET_RX_WINDOW && !memcmp(buf, big, NET_RX_WINDOW));
  CHECK(last_seg().window == NET_RX_WINDOW); /* the window opening was announced */
  tcp_in(40001, 80, 5001 + fed, iss2 + 1, 0x11, 65535, 0, 0, 0);
  CHECK(last_seg().ack == 5002 + fed);
  CHECK(osnet_readable(id2) && osnet_read(id2, buf, 10) == -1);
  CHECK(osnet_write(id2, (const uint8_t *)"bye", 3) == 3); /* still ours to write on */
  osnet_close(id2);
  s = last_seg();
  CHECK(s.flags & 1);
  tcp_in(40001, 80, 5002 + fed, s.seq + 1, 0x10, 65535, 0, 0, 0);
  CHECK(live == 2);

  /* a reset from the peer ends the connection for the program */
  tcp_in(40002, 80, 9000, 0, 2, 65535, 0, 0, 1);
  uint32_t iss3 = last_seg().seq;
  tcp_in(40002, 80, 9001, iss3 + 1, 0x10, 65535, 0, 0, 0);
  int id3 = osnet_accept(80, who, sizeof who);
  tcp_in(40002, 80, 9001, 0, 4, 0, 0, 0, 0);
  CHECK(osnet_readable(id3) && osnet_read(id3, buf, 1) == -1 && osnet_write(id3, buf, 1) == -1);
  osnet_close(id3);
  CHECK(live == 2);

  /* no memory for a SYN: no answer, and nothing kept */
  allocs_left = 0;
  clear();
  tcp_in(40003, 80, 100, 0, 2, 65535, 0, 0, 1);
  CHECK(sent_count == 0 && net_stats.refused_memory == 1 && live == 2);
  allocs_left = 1000;

  /* no memory for the buffers when the handshake completes: a reset, and nothing kept */
  tcp_in(40005, 80, 100, 0, 2, 65535, 0, 0, 1);
  uint32_t iss5 = last_seg().seq;
  CHECK(live == 3);
  allocs_left = 0;
  clear();
  tcp_in(40005, 80, 101, iss5 + 1, 0x10, 65535, 0, 0, 0);
  CHECK(sent_count == 1 && (last_seg().flags & 4) && net_stats.refused_memory == 2 && live == 2);
  CHECK(osnet_accept(80, who, sizeof who) == -1);
  allocs_left = 1000;

  /* a busy link: what it refused is not counted as sent, and goes at the
   * next tick with no wait for the resend timer */
  tcp_in(40006, 80, 100, 0, 2, 65535, 0, 0, 1);
  uint32_t iss6 = last_seg().seq;
  tcp_in(40006, 80, 101, iss6 + 1, 0x10, 65535, 0, 0, 0);
  int id6 = osnet_accept(80, who, sizeof who);
  clear();
  busy_next = 1;
  CHECK(osnet_write(id6, big, 100) == 100 && sent_count == 0);
  net_tick(); /* no time has passed */
  CHECK(sent_count == 1 && last_seg().seq == iss6 + 1 && last_seg().len == 100);
  /* the same for the closing FIN and for an acknowledgement owed */
  tcp_in(40006, 80, 101, iss6 + 101, 0x10, 65535, 0, 0, 0);
  clear();
  busy_next = 1;
  osnet_close(id6);
  CHECK(sent_count == 0);
  net_tick();
  CHECK(sent_count == 1 && (last_seg().flags & 1));
  clear();
  busy_next = 1;
  tcp_in(40006, 80, 101, iss6 + 102, 0x11, 65535, 0, 0, 0);
  CHECK(sent_count == 0 && live == 3);
  net_tick();
  CHECK(sent_count == 1 && last_seg().ack == 102 && live == 2);

  /* a peer that stops answering is given up on */
  tcp_in(40004, 80, 100, 0, 2, 65535, 0, 0, 1);
  uint32_t iss4 = last_seg().seq;
  tcp_in(40004, 80, 101, iss4 + 1, 0x10, 65535, 0, 0, 0);
  int id4 = osnet_accept(80, who, sizeof who);
  CHECK(osnet_write(id4, big, 100) == 100);
  for (int i = 0; i < 400 && osnet_write(id4, big, 0) == 0; i++) { now += 1000; net_tick(); }
  CHECK(osnet_write(id4, big, 1) == -1);
  osnet_close(id4);
  /* A host with no room for another connection: the peer is told so in the
   * host's words and the connection is closed, with no buffers taken and
   * nothing for the program. A regression here is a visitor left waiting
   * on a board that is full, or a refused connection that is never freed. */
  CHECK(live == 2);
  full = 1;
  tcp_in(40200, 80, 700, 0, 2, 65535, 0, 0, 1);
  uint32_t iss7 = last_seg().seq;
  clear();
  tcp_in(40200, 80, 701, iss7 + 1, 0x10, 65535, 0, 0, 0);
  s = last_seg();
  CHECK(sent_count == 1 && s.ok && s.flags == 0x19 && s.seq == iss7 + 1 && s.len == sizeof sorry - 1 && !memcmp(s.data, sorry, s.len));
  CHECK(net_stats.refused_full == 1 && live == 3 && !osnet_waiting(80) && osnet_accept(80, who, sizeof who) == -1);
  /* its request is acknowledged and read by nobody */
  clear();
  tcp_in(40200, 80, 701, iss7 + 1, 0x18, 65535, (const uint8_t *)"GET / HTTP/1.1\r\n\r\n", 18, 0);
  CHECK(sent_count == 1 && last_seg().flags == 0x10 && last_seg().ack == 719);
  /* the reply was lost: it goes again when the timer runs out */
  clear();
  now += 1000; net_tick();
  CHECK(sent_count == 1 && last_seg().flags == 0x19 && last_seg().seq == iss7 + 1 && last_seg().len == sizeof sorry - 1);
  /* A partial ACK leaves only the suffix. Once the body is acknowledged
   * a lost FIN must be sent at the original end without another body. */
  CHECK(net_outstanding() == 0);
  tcp_in(40200, 80, 719, iss7 + 11, 0x10, 65535, 0, 0, 0);
  clear();
  now += 5000; net_tick();
  s = last_seg();
  CHECK(sent_count == 1 && s.seq == iss7 + 11 && s.flags == 0x19 &&
        s.len == sizeof sorry - 11 && !memcmp(s.data, sorry + 10, s.len));
  tcp_in(40200, 80, 719, iss7 + sizeof sorry, 0x10, 65535, 0, 0, 0);
  clear();
  now += 10000; net_tick();
  s = last_seg();
  CHECK(sent_count == 1 && s.seq == iss7 + sizeof sorry && s.len == 0 && s.flags == 0x11);
  /* the peer has it and closes: nothing is kept */
  clear();
  tcp_in(40200, 80, 719, iss7 + 1 + sizeof sorry, 0x11, 65535, 0, 0, 0);
  CHECK(sent_count == 1 && last_seg().flags == 0x10 && last_seg().ack == 720 && live == 2);
  /* a peer that never closes its side is dropped after the linger */
  tcp_in(40201, 80, 700, 0, 2, 65535, 0, 0, 1);
  tcp_in(40201, 80, 701, last_seg().seq + 1, 0x10, 65535, 0, 0, 0);
  tcp_in(40201, 80, 701, last_seg().seq + last_seg().len + 1, 0x10, 65535, 0, 0, 0);
  CHECK(live == 3);
  now += 31000; net_tick();
  CHECK(live == 2);
  /* a reply longer than the peer's segments (it named no MSS: 536) cannot
   * go in one: the connection is reset, and nothing is kept */
  full = 2;
  tcp_in(40203, 80, 700, 0, 2, 65535, 0, 0, 0);
  uint32_t iss9 = last_seg().seq;
  clear();
  tcp_in(40203, 80, 701, iss9 + 1, 0x10, 65535, 0, 0, 0);
  CHECK(sent_count == 1 && (last_seg().flags & 4) && live == 2 && net_stats.refused_full == 3);
  /* room again: connections are the program's as before */
  full = 0;
  tcp_in(40202, 80, 700, 0, 2, 65535, 0, 0, 1);
  tcp_in(40202, 80, 701, last_seg().seq + 1, 0x10, 65535, 0, 0, 0);
  int id8 = osnet_accept(80, who, sizeof who);
  CHECK(id8 >= 0 && net_stats.refused_full == 3);
  osnet_close(id8);
  tcp_in(40202, 80, 701, 0, 4, 65535, 0, 0, 0);
  CHECK(live == 2);
#if NET_ACCEPT_LIMIT == 1
  /* Two handshake completions, one application slot. Repeat the first
   * SYN to distinguish duplicates from the stack's own retransmits. */
  unsigned before = net_stats.syn_in, repeats = net_stats.syn_repeat;
  clear();
  for (int k = 0; k < 2; k++) {
    tcp_in(40100+k, 80, 500, 0, 2, 65535, 0, 0, 1);
    if (!k) tcp_in(40100+k, 80, 500, 0, 2, 65535, 0, 0, 1);
    tcp_in(40100+k, 80, 501, last_seg().seq+1, 0x10, 65535, 0, 0, 0);
  }
  CHECK(net_stats.syn_in == before+3 && net_stats.syn_repeat == repeats+1);
  CHECK(net_outstanding() == 2);
  int first = osnet_accept(80, who, sizeof who);
  CHECK(first >= 0 && !osnet_waiting(80) && osnet_accept(80, who, sizeof who) < 0);
  CHECK(net_outstanding() == 2);
  osnet_close(first);
  CHECK(net_outstanding() == 1);
  CHECK(osnet_waiting(80));
  int second = osnet_accept(80, who, sizeof who);
  CHECK(second >= 0 && first != second);
  osnet_close(second);
  CHECK(net_outstanding() == 0);
  tcp_in(40100, 80, 501, 0, 4, 65535, 0, 0, 0);
  tcp_in(40101, 80, 501, 0, 4, 65535, 0, 0, 0);
#endif
  osnet_unlisten(80);
  CHECK(live == 2);

  /* mDNS and DNS-SD. A regression here is a board nobody can find by name:
   * no announcement, an answer a resolver rejects (checksum, TTL 255,
   * counts), a question about someone else answered, or a crafted name
   * that sends the reader outside the message. */
  CHECK(net_mdns("two.labels", 80) == 0 && net_mdns("", 80) == 0);
  CHECK(net_mdns("0123456789012345678901234567890123456789012345678901234567890123", 80) == 0);
  clear();
  now += 5000; net_tick();
  CHECK(sent_count == 0); /* nothing is said before a name is given */
  CHECK(net_mdns("Logbook", 6700) == 1);
  net_tick();
  CHECK(sent_count == 2);
  { /* the membership report, then the announcement */
    const uint8_t *h = sent[0] + 14;
    CHECK(!memcmp(sent[0], group_mac, 6) && h[9] == 2 && h[8] == 1 && g32(h + 16) == GROUP_IP && h[20] == 0x16 && g32(h + 24) == GROUP_IP && csum(h + 20, 8, 0) == 0);
    reply_t r = reply_at(1);
    CHECK(r.ok && !memcmp(sent[1], group_mac, 6) && r.to == GROUP_IP && r.dport == 5353 && r.ttl_ip == 255 && r.id == 0 && r.qd == 0);
    CHECK(r.an == 6 && r.ar == 0 && r.answer_types == (T_A | T_PTR | T_TXT | T_SRV | T_NSEC));
    CHECK(r.a == MY_IP && r.ttl_a == 120 && r.port == 6700 && !strcmp(r.owner_a, "Logbook.local") && !strcmp(r.target, "Logbook.local"));
  }
  clear(); now += 500; net_tick();
  CHECK(sent_count == 0);
  now += 500; net_tick();
  CHECK(sent_count == 2 && reply_at(1).an == 6); /* the second announcement, a second later */
  clear(); now += 5000; net_tick();
  CHECK(sent_count == 0); /* and no third */
  /* the address, asked of the group in another case */
  ask(GROUP_IP, group_mac, 5353, 0, "logbook.LOCAL", 1, 1);
  { reply_t r = reply_at(0);
    CHECK(sent_count == 1 && r.ok && r.to == GROUP_IP && r.ttl_ip == 255 && r.an == 1 && r.answer_types == T_A && r.extra_types == T_NSEC && r.a == MY_IP); }
  clear();
  /* "answer me alone" (the class's top bit) */
  ask(GROUP_IP, group_mac, 5353, 0, "logbook.local", 1, 0x8001);
  { reply_t r = reply_at(0);
    CHECK(sent_count == 1 && r.ok && r.to == PEER_IP && !memcmp(sent[0], peer_mac, 6) && r.dport == 5353 && r.a == MY_IP); }
  clear();
  /* an IPv6 address: the name is here and has none */
  ask(GROUP_IP, group_mac, 5353, 0, "logbook.local", 28, 1);
  { reply_t r = reply_at(0); CHECK(sent_count == 1 && r.ok && r.an == 1 && r.answer_types == T_NSEC && r.ar == 0); }
  clear();
  /* browsing: the service type, then the list of types */
  ask(GROUP_IP, group_mac, 5353, 0, "_http._tcp.local", 12, 1);
  { reply_t r = reply_at(0);
    CHECK(sent_count == 1 && r.ok && r.an == 1 && r.answer_types == T_PTR && r.ar == 4 && r.extra_types == (T_SRV | T_TXT | T_A | T_NSEC) && r.port == 6700); }
  clear();
  ask(GROUP_IP, group_mac, 5353, 0, "_services._dns-sd._udp.local", 12, 1);
  { reply_t r = reply_at(0); CHECK(sent_count == 1 && r.ok && r.an == 1 && r.answer_types == T_PTR && r.ar == 0); }
  clear();
  ask(GROUP_IP, group_mac, 5353, 0, "logbook._http._tcp.local", 255, 1);
  { reply_t r = reply_at(0); CHECK(sent_count == 1 && r.ok && r.an == 2 && r.answer_types == (T_SRV | T_TXT) && r.extra_types == (T_A | T_NSEC)); }
  clear();
  /* not ours: another host, a longer name that starts like ours, another
   * service, another class, and a response that repeats our name */
  ask(GROUP_IP, group_mac, 5353, 0, "inventory.local", 1, 1);
  ask(GROUP_IP, group_mac, 5353, 0, "logbook.local.lan", 1, 1);
  ask(GROUP_IP, group_mac, 5353, 0, "logbook", 1, 1);
  ask(GROUP_IP, group_mac, 5353, 0, "_ipp._tcp.local", 12, 1);
  ask(GROUP_IP, group_mac, 5353, 0, "logbook.local", 1, 3);
  { uint8_t m[64] = {0}; m[2] = 0x84; be16(m + 4, 1); uint32_t n = 12 + put_name(m + 12, "logbook.local"); be16(m + n, 1); be16(m + n + 2, 1);
    mdns_in(GROUP_IP, group_mac, 5353, m, n + 4); }
  CHECK(sent_count == 0);
  /* an ordinary resolver, from its own port to our address: its id and
   * question come back, and nothing lives longer than ten seconds */
  ask(MY_IP, my_mac, 40000, 0x1234, "logbook.local", 1, 1);
  { reply_t r = reply_at(0);
    CHECK(sent_count == 1 && r.ok && r.to == PEER_IP && r.dport == 40000 && r.id == 0x1234 && r.qd == 1 && r.a == MY_IP && r.ttl_a == 10); }
  clear();
  /* two questions, the second's name ending in a pointer to the first */
  { uint8_t m[100] = {0}; be16(m + 4, 2);
    uint32_t n = 12 + put_name(m + 12, "_http._tcp.local"); be16(m + n, 12); be16(m + n + 2, 1); n += 4;
    m[n++] = 7; memcpy(m + n, "logbook", 7); n += 7; m[n++] = 0xc0; m[n++] = 12; be16(m + n, 33); be16(m + n + 2, 1); n += 4;
    mdns_in(GROUP_IP, group_mac, 5353, m, n);
    reply_t r = reply_at(0);
    CHECK(sent_count == 1 && r.ok && r.an == 2 && r.answer_types == (T_PTR | T_SRV)); }
  clear();
  /* names that must not be followed: a pointer to itself, one pointing
   * forwards, a label running past the end, a message cut in the question */
  { uint8_t m[40] = {0}; be16(m + 4, 1); m[12] = 0xc0; m[13] = 12; m[15] = 1; m[17] = 1; mdns_in(GROUP_IP, group_mac, 5353, m, 18); }
  { uint8_t m[40] = {0}; be16(m + 4, 1); m[12] = 0xc0; m[13] = 20; m[15] = 1; m[17] = 1; mdns_in(GROUP_IP, group_mac, 5353, m, 24); }
  { uint8_t m[40] = {0}; be16(m + 4, 1); m[12] = 63; memcpy(m + 13, "logbook", 7); mdns_in(GROUP_IP, group_mac, 5353, m, 22); }
  { uint8_t m[40] = {0}; be16(m + 4, 1); uint32_t n = 12 + put_name(m + 12, "logbook.local"); mdns_in(GROUP_IP, group_mac, 5353, m, n + 2); }
  { uint8_t m[40] = {0}; be16(m + 4, 9); mdns_in(GROUP_IP, group_mac, 5353, m, 12); }
  CHECK(sent_count == 0);
  /* a router asks who is in which group */
  { uint8_t q[8] = {0x11, 100}; be16(q + 2, csum(q, 8, 0)); ip_in(PEER_IP, 0xe0000001u, 2, q, 8, group_mac);
    CHECK(sent_count == 1 && sent[0][14 + 9] == 2 && sent[0][14 + 20] == 0x16); }
  clear();
  /* off again */
  CHECK(net_mdns(0, 0) == 1);
  ask(GROUP_IP, group_mac, 5353, 0, "logbook.local", 1, 1);
  CHECK(sent_count == 0);

  printf(fails ? "net: %d FAILED\n" : "net: PASS\n", fails);
  return fails != 0;
}
