/* net.c -- see net.h. */
#include "net.h"
#include "../os/osnet.h"
#include <stddef.h>

net_stats_t net_stats;
static net_host_t host;
static uint8_t mac[6];
static uint32_t ip, mask, gateway;
static uint8_t out[1514];
enum { ETH = 14, IPH = 20, UDPH = 8, TCPH = 20, MSS = 1460 };

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void copy(uint8_t *to, const uint8_t *from, uint32_t n) { for (uint32_t i = 0; i < n; i++) to[i] = from[i]; }
static void zero(uint8_t *to, uint32_t n) { for (uint32_t i = 0; i < n; i++) to[i] = 0; }
static int since(uint32_t at, uint32_t ms) { return (uint32_t)(host.now_ms() - at) >= ms; }

/* the Internet checksum's running sum over n bytes */
static uint32_t sum(const uint8_t *p, uint32_t n, uint32_t acc) {
  for (uint32_t i = 0; i + 1 < n; i += 2) acc += (uint32_t)p[i] << 8 | p[i + 1];
  if (n & 1) acc += (uint32_t)p[n - 1] << 8;
  return acc;
}
static uint16_t fold(uint32_t acc) {
  while (acc >> 16) acc = (acc & 0xffff) + (acc >> 16);
  return (uint16_t)~acc;
}

static int eth_send(const uint8_t *to, uint16_t type, uint32_t payload) {
  copy(out, to, 6);
  copy(out + 6, mac, 6);
  wr16(out + 12, type);
  int r = host.send(out, ETH + payload);
  if (r > 0) net_stats.frames_out++; else net_stats.send_busy++;
  return r > 0;
}

static uint8_t ip_ttl = 64; /* mdns.inc sends with 255 and 1 */

/* an IPv4 packet whose payload is already at out + ETH + IPH */
static int ip_send(const uint8_t *to_mac, uint32_t from, uint32_t to, uint8_t protocol, uint32_t payload) {
  static uint16_t id;
  uint8_t *h = out + ETH;
  h[0] = 0x45; h[1] = 0;
  wr16(h + 2, IPH + payload);
  wr16(h + 4, ++id);
  wr16(h + 6, 0x4000); /* do not fragment */
  h[8] = ip_ttl; h[9] = protocol;
  wr16(h + 10, 0);
  wr32(h + 12, from);
  wr32(h + 16, to);
  wr16(h + 10, fold(sum(h, IPH, 0)));
  return eth_send(to_mac, 0x0800, IPH + payload);
}

#include "sntp.inc"
#include "mdns.inc"

/* ---- DHCP ------------------------------------------------------------------ */
/* RENEWING asks the server that gave the lease, from half its life;
 * REBINDING asks anyone, by broadcast, from seven eighths (RFC 2131 4.4.5). */
enum { D_INIT, D_SELECTING, D_REQUESTING, D_BOUND, D_RENEWING, D_REBINDING };
static struct {
  int state, tries;
  uint32_t xid, at, wait, offered, server, lease_s, age_s, age_ms, last;
  uint8_t server_mac[6];
} dhcp;
static const uint8_t everyone[6] = {255, 255, 255, 255, 255, 255};

static void dhcp_send(int type) {
  uint8_t *u = out + ETH + IPH, *b = u + UDPH;
  int renewing = dhcp.state == D_RENEWING || dhcp.state == D_REBINDING;
  zero(b, 300);
  b[0] = 1; b[1] = 1; b[2] = 6;
  wr32(b + 4, dhcp.xid);
  if (!renewing) wr16(b + 10, 0x8000); /* answer by broadcast: no address to be reached at yet */
  if (renewing) wr32(b + 12, ip);
  copy(b + 28, mac, 6);
  wr32(b + 236, 0x63825363);
  uint8_t *o = b + 240;
  *o++ = 53; *o++ = 1; *o++ = (uint8_t)type;
  if (type == 3 && !renewing) {
    *o++ = 50; *o++ = 4; wr32(o, dhcp.offered); o += 4;
    *o++ = 54; *o++ = 4; wr32(o, dhcp.server); o += 4;
  }
  *o++ = 55; *o++ = 3; *o++ = 1; *o++ = 3; *o++ = 51; /* mask, router, lease */
  *o++ = 255;
  uint32_t n = (uint32_t)(o - b) < 300 ? 300 : (uint32_t)(o - b);
  wr16(u, 68); wr16(u + 2, 67); wr16(u + 4, UDPH + n); wr16(u + 6, 0);
  if (dhcp.state == D_REBINDING) ip_send(everyone, ip, 0xffffffffu, 17, UDPH + n);
  else if (renewing) ip_send(dhcp.server_mac, ip, dhcp.server, 17, UDPH + n);
  else ip_send(everyone, 0, 0xffffffffu, 17, UDPH + n);
  net_stats.dhcp_out++;
  dhcp.at = host.now_ms();
}

static void tcp_reset_all(void);

static void dhcp_input(const uint8_t *frame, const uint8_t *b, uint32_t n) {
  if (n < 244 || b[0] != 2 || rd32(b + 4) != dhcp.xid || rd32(b + 236) != 0x63825363) return;
  for (int i = 0; i < 6; i++) if (b[28 + i] != mac[i]) return;
  uint32_t type = 0, server = 0, lease = 0, m = 0, router = 0;
  for (uint32_t i = 240; i < n && b[i] != 255;) {
    if (b[i] == 0) { i++; continue; }
    if (i + 2 > n || i + 2 + b[i + 1] > n) return;
    const uint8_t *v = b + i + 2;
    uint32_t len = b[i + 1];
    if (b[i] == 53 && len == 1) type = v[0];
    else if (b[i] == 54 && len == 4) server = rd32(v);
    else if (b[i] == 51 && len == 4) lease = rd32(v);
    else if (b[i] == 1 && len == 4) m = rd32(v);
    else if (b[i] == 3 && len >= 4) router = rd32(v);
    i += 2 + len;
  }
  if (dhcp.state == D_SELECTING && type == 2 && server) {
    dhcp.offered = rd32(b + 16);
    dhcp.server = server;
    dhcp.state = D_REQUESTING;
    dhcp.tries = 0;
    dhcp.wait = 2000;
    dhcp_send(3);
  } else if ((dhcp.state == D_REQUESTING || dhcp.state == D_RENEWING || dhcp.state == D_REBINDING) && type == 5 && lease) {
    ip = rd32(b + 16);
    mask = m;
    gateway = router;
    dhcp.lease_s = lease;
    dhcp.age_s = dhcp.age_ms = 0;
    dhcp.last = host.now_ms();
    copy(dhcp.server_mac, frame + 6, 6);
    dhcp.state = D_BOUND;
  } else if ((dhcp.state == D_REQUESTING || dhcp.state == D_RENEWING || dhcp.state == D_REBINDING) && type == 6) {
    net_link_down();
  }
}

static void dhcp_tick(void) {
  uint32_t now = host.now_ms();
  if (dhcp.state == D_INIT) {
    dhcp.xid = host.entropy();
    dhcp.state = D_SELECTING;
    dhcp.wait = 2000;
    dhcp_send(1);
  } else if (dhcp.state == D_SELECTING || dhcp.state == D_REQUESTING) {
    if (!since(dhcp.at, dhcp.wait)) return;
    if (dhcp.state == D_REQUESTING && ++dhcp.tries > 3) { dhcp.state = D_INIT; return; }
    dhcp_send(dhcp.state == D_SELECTING ? 1 : 3);
    if (dhcp.wait < 16000) dhcp.wait *= 2;
  } else {
    /* the lease's age in seconds, however long the millisecond clock runs */
    dhcp.age_ms += now - dhcp.last;
    dhcp.last = now;
    dhcp.age_s += dhcp.age_ms / 1000;
    dhcp.age_ms %= 1000;
    if (dhcp.age_s >= dhcp.lease_s) { net_link_down(); return; }
    if (dhcp.state == D_BOUND && dhcp.age_s >= dhcp.lease_s / 2) {
      dhcp.state = D_RENEWING;
      dhcp.xid = host.entropy();
      dhcp.wait = 10000;
      dhcp_send(3);
    } else if (dhcp.state == D_RENEWING && dhcp.age_s >= dhcp.lease_s - dhcp.lease_s / 8) {
      dhcp.state = D_REBINDING;
      dhcp.wait = 10000;
      dhcp_send(3);
    } else if ((dhcp.state == D_RENEWING || dhcp.state == D_REBINDING) && since(dhcp.at, dhcp.wait)) {
      dhcp_send(3);
      if (dhcp.wait < 60000) dhcp.wait *= 2;
    }
  }
}

/* ---- TCP ------------------------------------------------------------------- */
/* REFUSING: the handshake finished while the host had no room for another
 * connection (net_host_t refuse). It holds its header alone, sends the
 * host's reply and a FIN in one segment, and takes and discards whatever
 * the peer sends until the peer has closed too. The program never sees it. */
enum { SYN_RCVD = 1, OPEN = 2, REFUSING = 3 };
enum { F_FIN = 1, F_SYN = 2, F_RST = 4, F_PSH = 8, F_ACK = 16 };
typedef struct {
  uint8_t state, accepted, app_closed, peer_fin, reset, fin_sent, fin_acked, want_ack;
  uint8_t peer_mac[6];
  uint16_t local, remote, mss;
  uint32_t peer, order;
  uint32_t iss, snd_una, snd_nxt, snd_max, rcv_nxt, peer_wnd, cwnd, dupacks;
  uint32_t rto, timer_at, retries, linger_at;
  uint8_t timer_on, timing;
  uint32_t timed_seq, timed_at, srtt, rttvar;
  uint32_t rx_head, rx_tail;        /* counts: head - tail bytes wait for the program */
  uint32_t tx_start, tx_len;        /* tx_len bytes from sequence snd_una, starting at tx[tx_start] */
  uint8_t rx[NET_RX_WINDOW], tx[NET_TX_BUFFER];
} conn_t;
_Static_assert(sizeof(conn_t) <= NET_TX_BUFFER + NET_RX_WINDOW + NET_CONN_HEADER,
               "a connection's own fields outgrew NET_CONN_HEADER (net.h)");

static conn_t **conns;
static uint32_t conn_cap, arrivals;

uint32_t net_outstanding(void) {
  uint32_t count = 0;
  for (uint32_t i = 0; i < conn_cap; ++i) {
    const conn_t *c = conns[i];
    if (c && c->state == OPEN && !c->app_closed && !c->reset) ++count;
  }
  return count;
}
static uint16_t *ports;
static uint32_t port_n, port_cap;

static int seq_lt(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; }
static int seq_le(uint32_t a, uint32_t b) { return (int32_t)(a - b) <= 0; }
static uint32_t rx_free(const conn_t *c) { return NET_RX_WINDOW - (c->rx_head - c->rx_tail); }

/* a segment with no connection behind it: flags and numbers given outright */
/* 1 when the frame left; 0 when the link was busy, and then nothing of it
 * may be counted as sent. */
static int tcp_raw(const uint8_t *to_mac, uint32_t to, uint16_t from_port, uint16_t to_port, uint32_t seq, uint32_t ack,
                    uint8_t flags, uint32_t window, const uint8_t *data, uint32_t n, uint16_t mss_option) {
  uint8_t *t = out + ETH + IPH;
  uint32_t header = mss_option ? TCPH + 4 : TCPH;
  wr16(t, from_port); wr16(t + 2, to_port);
  wr32(t + 4, seq); wr32(t + 8, ack);
  t[12] = (uint8_t)(header / 4 << 4); t[13] = flags;
  wr16(t + 14, window > 65535 ? 65535 : window);
  wr16(t + 16, 0); wr16(t + 18, 0);
  if (mss_option) { t[20] = 2; t[21] = 4; wr16(t + 22, mss_option); }
  if (n) copy(t + header, data, n);
  uint8_t pseudo[12];
  wr32(pseudo, ip); wr32(pseudo + 4, to);
  pseudo[8] = 0; pseudo[9] = 6; wr16(pseudo + 10, header + n);
  wr16(t + 16, fold(sum(t, header + n, sum(pseudo, 12, 0))));
  if (!ip_send(to_mac, ip, to, 6, header + n)) return 0;
  net_stats.tcp_out++;
  if (flags & F_RST) net_stats.resets_out++;
  return 1;
}

/* Every segment carries the acknowledgement, so one that leaves settles a
 * pending one; one the link refused settles nothing. */
static int tcp_segment(conn_t *c, uint32_t seq, uint8_t flags, const uint8_t *data, uint32_t n) {
  if (!tcp_raw(c->peer_mac, c->peer, c->local, c->remote, seq, c->rcv_nxt, flags, rx_free(c), data, n,
               (flags & F_SYN) ? MSS : 0)) return 0;
  c->want_ack = 0;
  return 1;
}

static void arm(conn_t *c) { c->timer_on = 1; c->timer_at = host.now_ms(); }

/* what a refused connection is sent: the host's words, asked for when the
 * handshake completes and the same for every connection (net_host_t refuse) */
static const uint8_t *refusal;
static uint32_t refusal_n;

/* Send what may be sent now. Nothing is counted as sent unless the link
 * took it: a refused segment is offered again at the next tick (tcp_tick
 * calls this for every connection), not left to the resend timer. */
static void tcp_output(conn_t *c) {
  if (c->reset) return;
  if (c->state == SYN_RCVD) {
    if (!c->timer_on && tcp_segment(c, c->iss, F_SYN | F_ACK, 0, 0)) arm(c);
    return;
  }
  if (c->state == REFUSING) {
    /* snd_una may point into the response, or at just the FIN.
     * Sequence subtraction is modulo 2^32 even when the ISS wraps. */
    if (!c->fin_acked && c->snd_nxt == c->snd_una) {
      uint32_t done = c->snd_una - (c->iss + 1);
      uint32_t left = refusal_n - done;
      if (tcp_segment(c, c->snd_una, F_ACK | F_FIN | (left ? F_PSH : 0), refusal + done, left)) {
        c->snd_nxt = c->snd_max = c->snd_una + left + 1;
        c->fin_sent = 1;
        arm(c);
      }
    } else if (c->want_ack) tcp_segment(c, c->snd_nxt, F_ACK, 0, 0);
    return;
  }
  for (;;) {
    uint32_t offset = c->snd_nxt - c->snd_una;
    if (c->fin_sent && offset) offset--; /* the FIN's own number is not a buffer byte */
    uint32_t pending = c->tx_len > offset ? c->tx_len - offset : 0;
    uint32_t window = c->peer_wnd < c->cwnd ? c->peer_wnd : c->cwnd;
    uint32_t room = window > offset ? window - offset : 0;
    /* a closed window is probed with one byte each time the timer runs out */
    if (!room && pending && !offset && !c->timer_on) room = 1;
    uint32_t k = pending < room ? pending : room;
    if (k > c->mss) k = c->mss;
    if (!k || c->fin_sent) break;
    /* the bytes may wrap around the end of the buffer */
    static uint8_t piece[MSS];
    uint32_t start = (c->tx_start + offset) % NET_TX_BUFFER;
    for (uint32_t i = 0; i < k; i++) piece[i] = c->tx[(start + i) % NET_TX_BUFFER];
    if (!tcp_segment(c, c->snd_nxt, (uint8_t)(F_ACK | (k == pending ? F_PSH : 0)), piece, k)) break;
    if (!c->timing) { c->timing = 1; c->timed_seq = c->snd_nxt + k; c->timed_at = host.now_ms(); }
    c->snd_nxt += k;
    if (seq_lt(c->snd_max, c->snd_nxt)) c->snd_max = c->snd_nxt;
    if (!c->timer_on) arm(c);
  }
  if (c->app_closed && !c->fin_sent && c->snd_nxt - c->snd_una == c->tx_len && tcp_segment(c, c->snd_nxt, F_FIN | F_ACK, 0, 0)) {
    c->fin_sent = 1;
    c->snd_nxt++;
    if (seq_lt(c->snd_max, c->snd_nxt)) c->snd_max = c->snd_nxt;
    if (!c->timer_on) arm(c);
  }
  if (c->want_ack) tcp_segment(c, c->snd_nxt, F_ACK, 0, 0);
}

static void conn_free(uint32_t i) {
  host.free(conns[i]);
  conns[i] = 0;
}

/* A connection is done with once the program has let go of it and nothing
 * more can happen on the wire. One the program never saw goes at once. */
static void settle(uint32_t i) {
  conn_t *c = conns[i];
  if (!c) return;
  /* the peer's FIN is still to be acknowledged while want_ack stands */
  int wire_done = c->reset || (c->fin_acked && c->peer_fin && !c->want_ack);
  if ((c->app_closed && wire_done) || (!c->accepted && c->reset)) conn_free(i);
}

static void conn_reset(conn_t *c, int tell_peer) {
  if (tell_peer && !c->reset) tcp_raw(c->peer_mac, c->peer, c->local, c->remote, c->snd_nxt, c->rcv_nxt, F_RST | F_ACK, 0, 0, 0, 0);
  c->reset = 1;
  c->timer_on = 0;
}

static void tcp_reset_all(void) {
  for (uint32_t i = 0; i < conn_cap; i++) if (conns[i]) { conn_reset(conns[i], 0); settle(i); }
}

static int listening(uint16_t port) {
  for (uint32_t i = 0; i < port_n; i++) if (ports[i] == port) return 1;
  return 0;
}

/* A connection's place and its header. The buffers come when the peer
 * finishes the handshake (conn_open), so a SYN nobody follows up holds
 * about a hundred bytes while its answer is retried, not the buffers. */
static conn_t *conn_new(void) {
  uint32_t i = 0;
  while (i < conn_cap && conns[i]) i++;
  if (i == conn_cap) {
    uint32_t cap = conn_cap ? conn_cap * 2 : 8;
    conn_t **grown = host.alloc(cap * (uint32_t)sizeof *grown);
    if (!grown) return 0;
    for (uint32_t k = 0; k < cap; k++) grown[k] = k < conn_cap ? conns[k] : 0;
    if (conns) host.free(conns);
    conns = grown;
    conn_cap = cap;
  }
  conn_t *c = host.alloc((uint32_t)offsetof(conn_t, rx));
  if (!c) return 0;
  zero((uint8_t *)c, offsetof(conn_t, rx));
  conns[i] = c;
  return c;
}

/* The handshake is done: the connection gets its buffers. 0 when there is
 * no memory for them. */
static conn_t *conn_open(uint32_t i) {
  conn_t *full = host.alloc((uint32_t)sizeof *full);
  if (!full) return 0;
  copy((uint8_t *)full, (const uint8_t *)conns[i], offsetof(conn_t, rx));
  host.free(conns[i]);
  conns[i] = full;
  return full;
}

static void tcp_input(const uint8_t *frame, uint32_t from, const uint8_t *t, uint32_t n) {
  if (n < TCPH) return;
  uint32_t header = (uint32_t)(t[12] >> 4) * 4;
  if (header < TCPH || header > n) return;
  uint8_t pseudo[12];
  wr32(pseudo, from); wr32(pseudo + 4, ip);
  pseudo[8] = 0; pseudo[9] = 6; wr16(pseudo + 10, n);
  if (fold(sum(t, n, sum(pseudo, 12, 0)))) { net_stats.bad_checksum++; return; }
  net_stats.tcp_in++;
  uint16_t sport = rd16(t), dport = rd16(t + 2);
  uint32_t seq = rd32(t + 4), ack = rd32(t + 8), window = rd16(t + 14);
  uint8_t flags = t[13];
  if ((flags & (F_SYN | F_ACK)) == F_SYN) net_stats.syn_in++;
  const uint8_t *data = t + header;
  uint32_t len = n - header;

  uint32_t at = conn_cap;
  for (uint32_t i = 0; i < conn_cap; i++)
    if (conns[i] && !conns[i]->reset && conns[i]->peer == from && conns[i]->remote == sport && conns[i]->local == dport) { at = i; break; }

  if (at == conn_cap) {
    if (flags & F_RST) return;
    if ((flags & (F_SYN | F_ACK)) == F_SYN && listening(dport)) {
      conn_t *c = conn_new();
      if (!c) { net_stats.refused_memory++; return; } /* unanswered: the peer's SYN comes again */
      c->state = SYN_RCVD;
      c->peer = from; c->remote = sport; c->local = dport;
      copy(c->peer_mac, frame + 6, 6);
      c->order = arrivals++;
      c->mss = 536; /* what a peer that names no MSS accepts */
      for (uint32_t i = TCPH; i + 1 < header;) {
        if (t[i] == 0) break;
        if (t[i] == 1) { i++; continue; }
        if (t[i + 1] < 2 || i + t[i + 1] > header) break;
        if (t[i] == 2 && t[i + 1] == 4) c->mss = rd16(t + i + 2);
        i += t[i + 1];
      }
      if (c->mss > MSS) c->mss = MSS;
      if (c->mss < 64) c->mss = 64;
      c->iss = host.entropy();
      c->snd_una = c->iss; c->snd_nxt = c->snd_max = c->iss + 1;
      c->rcv_nxt = seq + 1;
      c->peer_wnd = window;
      c->cwnd = 10u * c->mss; /* the initial window of RFC 6928 */
      c->rto = 1000;
      tcp_output(c);
      return;
    }
    /* nobody here: say so, with the numbers the peer will accept */
    if (flags & F_ACK) tcp_raw(frame + 6, from, dport, sport, ack, 0, F_RST, 0, 0, 0, 0);
    else tcp_raw(frame + 6, from, dport, sport, 0, seq + len + ((flags & F_SYN) ? 1 : 0) + ((flags & F_FIN) ? 1 : 0), F_RST | F_ACK, 0, 0, 0, 0);
    return;
  }

  conn_t *c = conns[at];
  if (flags & F_RST) {
    /* only one that lands in the window is believed */
    if (seq_le(c->rcv_nxt, seq) && seq_lt(seq, c->rcv_nxt + NET_RX_WINDOW + 1)) { conn_reset(c, 0); settle(at); }
    return;
  }
  if (c->state == SYN_RCVD) {
    if ((flags & F_SYN) && !(flags & F_ACK)) { net_stats.syn_repeat++; c->timer_on = 0; tcp_output(c); return; } /* its SYN again: ours again */
    if (!(flags & F_ACK) || ack != c->iss + 1) return;
    uint32_t words = 0;
    const uint8_t *said = host.refuse ? host.refuse(&words) : 0;
    if (said && words && words <= c->mss) {
      /* no room for its work: told so in the host's words, with no buffers
       * taken. A reply longer than a segment would need one: reset below. */
      refusal = said; refusal_n = words;
      c->state = REFUSING;
      c->accepted = c->app_closed = 1; /* never the program's */
      c->snd_una = c->snd_nxt = c->snd_max = c->iss + 1;
      c->timer_on = 0;
      c->retries = 0;
      net_stats.refused_full++;
    } else if (said) {
      net_stats.refused_full++;
      conn_reset(c, 1);
      settle(at);
      return;
    }
  }
  if (c->state == REFUSING) {
    if ((flags & F_ACK) && seq_lt(c->snd_una, ack) && seq_le(ack, c->snd_max)) {
      c->snd_una = ack;
      c->retries = 0;
      c->timer_on = 0;
      if (ack == c->snd_max && c->fin_sent) { c->fin_acked = 1; c->linger_at = host.now_ms(); }
      else arm(c);
    }
    if (len || (flags & F_FIN)) {
      /* its request, read by nobody: acknowledged so that it stops sending */
      c->want_ack = 1;
      uint32_t skip = 0;
      int in_order = seq == c->rcv_nxt;
      if (!in_order && seq_lt(seq, c->rcv_nxt) && c->rcv_nxt - seq <= len) { skip = c->rcv_nxt - seq; in_order = 1; }
      if (in_order && !c->peer_fin) {
        c->rcv_nxt += len - skip;
        if (flags & F_FIN) { c->rcv_nxt++; c->peer_fin = 1; }
      }
    }
    tcp_output(c);
    settle(at);
    return;
  }
  if (c->state == SYN_RCVD) {
    conn_t *full = conn_open(at);
    if (!full) {
      /* said outright, so the peer does not wait on a connection that cannot be served */
      net_stats.refused_memory++;
      conn_reset(c, 1);
      settle(at);
      return;
    }
    c = full;
    c->state = OPEN;
    c->snd_una = c->iss + 1;
    c->timer_on = 0;
    c->retries = 0;
    net_stats.accepted++;
  } else if (flags & F_SYN) {
    return; /* a stray SYN on a live connection changes nothing */
  }

  /* where the peer is reached follows its frames, but only ones that
   * acknowledge what was really sent: a forged one does not move it */
  if ((flags & F_ACK) && seq_le(c->snd_una, ack) && seq_le(ack, c->snd_max)) copy(c->peer_mac, frame + 6, 6);

  if (flags & F_ACK) {
    if (seq_lt(c->snd_una, ack) && seq_le(ack, c->snd_max)) {
      uint32_t acked = ack - c->snd_una;
      if (c->fin_sent && ack == c->snd_max && acked > c->tx_len) { c->fin_acked = 1; acked--; }
      if (acked > c->tx_len) acked = c->tx_len;
      c->tx_start = (c->tx_start + acked) % NET_TX_BUFFER;
      c->tx_len -= acked;
      c->snd_una = ack;
      if (seq_lt(c->snd_nxt, ack)) c->snd_nxt = ack;
      if (c->timing && seq_le(c->timed_seq, ack)) {
        /* a round trip, by Jacobson's estimate, floor 200 ms */
        uint32_t r = host.now_ms() - c->timed_at;
        if (!c->srtt) { c->srtt = r; c->rttvar = r / 2; }
        else {
          uint32_t d = r > c->srtt ? r - c->srtt : c->srtt - r;
          c->rttvar = (3 * c->rttvar + d) / 4;
          c->srtt = (7 * c->srtt + r) / 8;
        }
        c->rto = c->srtt + 4 * c->rttvar;
        if (c->rto < 200) c->rto = 200;
        c->timing = 0;
      }
      if (c->cwnd < NET_TX_BUFFER) c->cwnd += c->mss;
      c->dupacks = 0;
      c->retries = 0;
      c->timer_on = 0;
      if (c->snd_una != c->snd_max) arm(c);
      if (c->fin_acked) c->linger_at = host.now_ms();
    } else if (ack == c->snd_una && !len && c->snd_una != c->snd_max && window == c->peer_wnd) {
      if (++c->dupacks == 3) {
        /* three repeats: the segment after `ack` was lost */
        c->snd_nxt = c->snd_una;
        if (c->fin_sent && !c->fin_acked) c->fin_sent = 0;
        c->cwnd = c->cwnd / 2 < c->mss ? c->mss : c->cwnd / 2;
        c->timing = 0;
        c->timer_on = 0;
        net_stats.resent++;
      }
    }
    c->peer_wnd = window;
  }

  if (len || (flags & F_FIN)) {
    c->want_ack = 1;
    uint32_t skip = 0;
    int in_order = 0;
    if (seq == c->rcv_nxt) in_order = 1;
    else if (seq_lt(seq, c->rcv_nxt) && c->rcv_nxt - seq <= len) { skip = c->rcv_nxt - seq; in_order = 1; } /* sent again, with more behind */
    if (in_order && !c->peer_fin) {
      uint32_t take = len - skip, room = rx_free(c);
      if (take > room) take = room;
      for (uint32_t i = 0; i < take; i++) c->rx[(c->rx_head + i) % NET_RX_WINDOW] = data[skip + i];
      c->rx_head += take;
      c->rcv_nxt += take;
      if ((flags & F_FIN) && take == len - skip) { c->rcv_nxt++; c->peer_fin = 1; }
    }
  }
  tcp_output(c);
  settle(at);
}

static void tcp_tick(void) {
  for (uint32_t i = 0; i < conn_cap; i++) {
    conn_t *c = conns[i];
    if (!c) continue;
    if (!c->reset && c->timer_on && since(c->timer_at, c->rto)) {
      c->timer_on = 0;
      if (c->state == SYN_RCVD || c->snd_una != c->snd_max) {
        if (++c->retries > 8) { conn_reset(c, 1); settle(i); continue; }
        /* everything unacknowledged goes again, slowly */
        c->snd_nxt = c->snd_una;
        if (c->state != SYN_RCVD && c->fin_sent && !c->fin_acked) c->fin_sent = 0;
        if (c->state == SYN_RCVD) c->snd_nxt = c->iss + 1;
        c->cwnd = c->mss;
        c->timing = 0;
        if (c->rto < 60000) c->rto *= 2;
        net_stats.resent++;
      }
    }
    /* our side is closed and acknowledged, and the peer never closes its own */
    if (!c->reset && c->app_closed && c->fin_acked && !c->peer_fin && since(c->linger_at, 30000)) conn_reset(c, 1);
    if (!c->reset) tcp_output(c);
    settle(i);
  }
}

/* ---- frames in ------------------------------------------------------------- */
void net_input(const uint8_t *f, uint32_t n) {
  if (n < ETH) return;
  net_stats.frames_in++;
  uint16_t type = rd16(f + 12);
  if (type == 0x0806) {
    const uint8_t *a = f + ETH;
    if (n < ETH + 28 || rd16(a) != 1 || rd16(a + 2) != 0x0800 || !ip || rd32(a + 24) != ip) return;
    if (rd16(a+6)==2) { time_arp(f); return; }
    if (rd16(a+6)!=1) return;
    net_stats.arp_in++;
    uint8_t *r = out + ETH;
    wr16(r, 1); wr16(r + 2, 0x0800); r[4] = 6; r[5] = 4; wr16(r + 6, 2);
    copy(r + 8, mac, 6); wr32(r + 14, ip);
    copy(r + 18, a + 8, 6); copy(r + 24, a + 14, 4);
    uint8_t to[6];
    copy(to, f + 6, 6);
    eth_send(to, 0x0806, 28);
    return;
  }
  if (type != 0x0800 || n < ETH + IPH) return;
  const uint8_t *h = f + ETH;
  uint32_t ihl = (uint32_t)(h[0] & 15) * 4, total = rd16(h + 2);
  if ((h[0] >> 4) != 4 || ihl < IPH || total < ihl || ETH + total > n) return;
  if (fold(sum(h, ihl, 0))) { net_stats.bad_checksum++; return; }
  if (rd16(h + 6) & 0x3fff) { net_stats.fragments++; return; }
  uint32_t from = rd32(h + 12), to = rd32(h + 16);
  const uint8_t *p = h + ihl;
  uint32_t len = total - ihl;
  if (h[9] == 17 && len >= UDPH && rd16(p + 2) == 68) {
    /* DHCP answers come before there is an address to be sent to */
    uint32_t ulen = rd16(p + 4);
    net_stats.dhcp_in++;
    if (ulen >= UDPH && ulen <= len) dhcp_input(f, p + UDPH, ulen - UDPH);
    return;
  }
  /* the local link's group traffic: name questions and a router's
   * membership queries (the latter go to 224.0.0.1 or the group) */
  if (ip && h[9] == 17 && len >= UDPH && rd16(p + 2) == MDNS_PORT && (to == MDNS_GROUP || to == ip)) {
    mdns_input(f, from, p, len);
    return;
  }
  if (ip && h[9] == 2 && (to == MDNS_GROUP || to == 0xe0000001u)) { igmp_input(p, len); return; }
  if (!ip || to != ip) { net_stats.not_for_us++; return; }
  if (h[9] == 17) { time_input(from,p,len); return; }
  if (h[9] == 1 && len >= 8 && p[0] == 8) {
    if (fold(sum(p, len, 0))) { net_stats.bad_checksum++; return; }
    if (len > sizeof out - ETH - IPH) return;
    uint8_t *r = out + ETH + IPH;
    uint8_t to_mac[6];
    copy(to_mac, f + 6, 6);
    copy(r, p, len);
    r[0] = 0; wr16(r + 2, 0);
    wr16(r + 2, fold(sum(r, len, 0)));
    net_stats.pings++;
    ip_send(to_mac, ip, from, 1, len);
  } else if (h[9] == 6) {
    tcp_input(f, from, p, len);
  }
}

void net_tick(void) {
  dhcp_tick();
  time_tick();
  mdns_tick();
  tcp_tick();
}

void net_init(const net_host_t *h) { host = *h; }

void net_start(const uint8_t m[6]) {
  copy(mac, m, 6);
  nt.state = TIME_IDLE;
  md.said_for = 0;
  ip = mask = gateway = 0;
  zero((uint8_t *)&dhcp, sizeof dhcp);
  zero((uint8_t *)&net_stats, sizeof net_stats);
}

uint32_t net_address(void) { return ip; }
uint32_t net_gateway(void) { return gateway; }

void net_link_down(void) {
  nt.state = TIME_IDLE;
  md.said_for = 0;
  ip = mask = gateway = 0;
  dhcp.state = D_INIT;
  tcp_reset_all();
}

/* ---- the program's side (hal/os/osnet.h) ----------------------------------- */
static conn_t *taken(int id) {
  if (id < 0 || (uint32_t)id >= conn_cap) return 0;
  conn_t *c = conns[id];
  return c && c->accepted && !c->app_closed ? c : 0;
}

int osnet_listen(uint16_t port, const char **why) {
  if (listening(port)) { *why = "Address already in use"; return -1; }
  if (port_n == port_cap) {
    uint32_t cap = port_cap ? port_cap * 2 : 4;
    uint16_t *grown = host.alloc(cap * (uint32_t)sizeof *grown);
    if (!grown) { *why = "Cannot allocate memory"; return -1; }
    for (uint32_t i = 0; i < port_n; i++) grown[i] = ports[i];
    if (ports) host.free(ports);
    ports = grown;
    port_cap = cap;
  }
  ports[port_n++] = port;
  return 0;
}

void osnet_unlisten(uint16_t port) {
  for (uint32_t i = 0; i < port_n; i++) if (ports[i] == port) { ports[i] = ports[--port_n]; break; }
  /* connections nobody accepted go with their listener */
  for (uint32_t i = 0; i < conn_cap; i++)
    if (conns[i] && !conns[i]->accepted && conns[i]->local == port) { conn_reset(conns[i], 1); settle(i); }
}

/* Optional admission control for render-heavy servers. TCP can finish
 * handshakes and buffer requests while the application drains its batch.
 * Both readiness and accept must apply the same per-listener limit. */
static int next_waiting(uint16_t port) {
#ifdef NET_ACCEPT_LIMIT
  _Static_assert(NET_ACCEPT_LIMIT > 0, "positive NET_ACCEPT_LIMIT required");
  unsigned active = 0;
  for (uint32_t i = 0; i < conn_cap; i++) {
    conn_t *c = conns[i];
    if (c && c->local == port && c->accepted && !c->app_closed &&
        ++active >= NET_ACCEPT_LIMIT) return -1;
  }
#endif
  int best = -1;
  for (uint32_t i = 0; i < conn_cap; i++) {
    conn_t *c = conns[i];
    if (c && !c->accepted && !c->reset && c->state == OPEN && c->local == port && (best < 0 || c->order < conns[best]->order)) best = (int)i;
  }
  return best;
}

int osnet_waiting(uint16_t port) { return next_waiting(port) >= 0; }

int osnet_accept(uint16_t port, char *peer, uint32_t cap) {
  int id = next_waiting(port);
  if (id < 0) return -1;
  conn_t *c = conns[id];
  c->accepted = 1;
  /* the peer as dotted decimal, cut to what the caller has room for */
  uint32_t k = 0;
  for (int part = 3; part >= 0; part--) {
    uint32_t v = (c->peer >> (8 * part)) & 255;
    char d[3];
    int n = 0;
    do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) { if (k + 1 < cap) peer[k++] = d[n - 1]; n--; }
    if (part && k + 1 < cap) peer[k++] = '.';
  }
  if (cap) peer[k] = 0;
  return id;
}

int osnet_readable(int id) {
  conn_t *c = taken(id);
  return !c || c->reset || c->peer_fin || c->rx_head != c->rx_tail;
}

int osnet_read(int id, uint8_t *into, uint32_t max) {
  conn_t *c = taken(id);
  if (!c) return -1;
  uint32_t have = c->rx_head - c->rx_tail, before = rx_free(c);
  if (!have) return c->reset || c->peer_fin ? -1 : 0;
  uint32_t k = have < max ? have : max;
  for (uint32_t i = 0; i < k; i++) into[i] = c->rx[(c->rx_tail + i) % NET_RX_WINDOW];
  c->rx_tail += k;
  /* a window that was too small for a segment and no longer is: tell the peer */
  if (!c->reset && before < c->mss && rx_free(c) >= c->mss) { c->want_ack = 1; tcp_output(c); }
  return (int)k;
}

int osnet_writable(int id) {
  conn_t *c = taken(id);
  return !c || c->reset || c->tx_len < NET_TX_BUFFER;
}

int osnet_write(int id, const uint8_t *from, uint32_t n) {
  conn_t *c = taken(id);
  if (!c || c->reset) return -1;
  uint32_t room = NET_TX_BUFFER - c->tx_len, k = n < room ? n : room;
  uint32_t end = (c->tx_start + c->tx_len) % NET_TX_BUFFER;
  for (uint32_t i = 0; i < k; i++) c->tx[(end + i) % NET_TX_BUFFER] = from[i];
  c->tx_len += k;
  if (k) tcp_output(c);
  return (int)k;
}

void osnet_close(int id) {
  conn_t *c = taken(id);
  if (!c) return;
  c->app_closed = 1;
  if (!c->reset) tcp_output(c);
  settle((uint32_t)id);
}
