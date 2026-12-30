/* tests/net.c -- host test of hal/net/net.c against a scripted peer.
 * cc -fsanitize=address,undefined -Ihal/net -Ihal/os tests/net.c hal/net/net.c -o /tmp/net && /tmp/net
 * The peer here builds its own frames and checksums, so a mistake in
 * net.c's is not hidden by the same mistake in the test. Covered: DHCP
 * (discover, request, bind), ARP, ping, a TCP connection end to end (open,
 * data both ways across several segments, a lost segment resent, the
 * program closing first, the peer closing first), a segment for nobody
 * (RST), a full receive window, and memory running out on a SYN.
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

int main(void) {
  net_host_t h = {send_frame, clock_ms, take, give, dice};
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
  osnet_unlisten(80);
  CHECK(live == 2);

  printf(fails ? "net: %d FAILED\n" : "net: PASS\n", fails);
  return fails != 0;
}
