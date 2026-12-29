/* qlink_sock.c -- the board's side of qlink_sock.h, giving hal/os/osnet.h.
 *
 * State is one record per connection number (a byte on the wire, so 256 of
 * them, each a few words until opened) and a grown list of listened ports.
 * A connection's receive buffer is allocated when the host opens it and
 * freed when the program closes it; if there is no memory the connection
 * is refused. What could not be sent because the link's window was full
 * (credits, closes, port announcements) is remembered and sent from
 * osnet_poll. */
#include "qlink_sock.h"
#include "../os/osnet.h"
#include "../os/csprng.h"

uint64_t hal_mtime(void); /* the board's free-running clock (hal.c) */
#include <stddef.h>

void *buddy_alloc(unsigned long bytes);
void *buddy_realloc(void *p, unsigned long bytes);
void buddy_free(void *p);

enum { FREE = 0, WAITING = 1, TAKEN = 2 };
typedef struct {
  uint8_t state;
  uint8_t ended;      /* the peer closed, or the host that knew it is gone */
  uint8_t stale;      /* its session is over: the host needs no CLOSE */
  uint8_t wire;
  uint16_t send_room;
  uint8_t aborted;
  uint8_t close_owed; /* closed here, CLOSE not yet sent */
  uint16_t port;
  uint16_t credit;    /* bytes read and not yet credited */
  uint32_t order;     /* arrival, for accept */
  uint32_t head, tail;
  uint8_t *rx;        /* QSOCK_WINDOW bytes */
  char peer[46];      /* an IPv6 address in text fits */
} conn_t;

typedef struct { uint16_t port; uint8_t announced, gone; } port_t;

static qport_t *port;
static conn_t conns[256];
static uint8_t slot[256], refuse[256];
static port_t *ports;
static uint32_t port_n, port_cap, arrivals, faults;
static uint8_t session;
/* the message being reassembled from the host */
static uint8_t head[4];
static uint32_t head_n, body_n, body_len;
static uint8_t open_body[2 + sizeof conns[0].peer];

static int emit(uint8_t op, uint8_t id, const uint8_t *payload, uint32_t n) {
  if (!qport_session(port) || !qlink_can_send(&port->link)) return 0;
  uint8_t frame[QLINK_PAYLOAD_MAX] = {op, id, (uint8_t)n, (uint8_t)(n >> 8)};
  for (uint32_t i = 0; i < n; i++) frame[4 + i] = payload[i];
  return qport_send(port, QLINK_CH_SOCKETS, frame, 4 + n) == 0;
}

static void drop(conn_t *c) {
  if (c->rx) buddy_free(c->rx);
  *c = (conn_t){0};
}

/* A whole message from the host. */
static void message(uint8_t op, uint8_t id, const uint8_t *body, uint32_t n) {
  conn_t *c = &conns[slot[id]];
  if (op == QSOCK_OPEN) {
    if (!id || n < 2 || slot[id] || refuse[id]) { faults++; return; }
    unsigned local = 1;
    while (local < 256 && (conns[local].state != FREE || conns[local].close_owed)) local++;
    if (local == 256) { refuse[id] = 1; return; }
    c = &conns[local];
    uint8_t *rx = buddy_alloc(QSOCK_WINDOW);
    if (!rx) { refuse[id] = 1; return; } /* refused: no memory for it */
    slot[id] = (uint8_t)local;
    *c = (conn_t){.wire = id, .send_room = QSOCK_WINDOW, .state = WAITING, .port = (uint16_t)(body[0] | body[1] << 8), .order = arrivals++, .rx = rx};
    uint32_t k = 0;
    for (; k + 2 < n && k + 1 < sizeof c->peer; k++) c->peer[k] = (char)body[2 + k];
    c->peer[k] = 0;
  } else if (op == QSOCK_CLOSE) {
    if (c->state == FREE) return; /* closed here first: the two crossed */
    c->ended = 1; /* the host frees the number when our CLOSE reaches it */
  } else if (op == QSOCK_DRAIN && n == 2) {
    if (!slot[id]) return; /* a drain crossed our close */
    unsigned bytes = body[0] | (unsigned)body[1] << 8;
    if (bytes <= QSOCK_WINDOW - c->send_room) c->send_room += bytes;
    else faults++;
  } else if (op == QSOCK_ABORT) {
    if (slot[id]) c->ended = c->aborted = 1;
  } else if (op == QSOCK_ENTROPY) {
    csprng_seed(body, n);
  } else {
    faults++;
  }
}

/* Bytes of the SOCKETS channel, in order. Never refuses: credits bound
 * what a correct host sends. */
static void new_session(void);
static int from_host(void *ctx, uint8_t ch, const uint8_t *b, uint32_t n) {
  (void)ctx;
  if (port->session != session) new_session();
  if (ch != QLINK_CH_SOCKETS) return 0;
  /* when the host's bytes arrive against this board's clock is not the
   * board's doing: stirred in, though never counted as a seed */
  csprng_stir((uint32_t)hal_mtime());
  for (uint32_t i = 0; i < n; i++) {
    if (head_n < 4) {
      head[head_n++] = b[i];
      if (head_n < 4) continue;
      body_len = (uint32_t)head[2] | (uint32_t)head[3] << 8;
      body_n = 0;
      if (body_len) continue;
    } else if (head[0] == QSOCK_DATA) {
      conn_t *c = &conns[slot[head[1]]];
      if (c->state != FREE && !c->ended && c->head - c->tail < QSOCK_WINDOW) c->rx[c->head++ % QSOCK_WINDOW] = b[i];
      else if (c->state != FREE && !c->ended) faults++; /* more than the window: the host broke the rule */
      body_n++;
    } else {
      if (body_n < sizeof open_body) open_body[body_n] = b[i];
      body_n++;
    }
    if (body_n == body_len) {
      if (head[0] != QSOCK_DATA) message(head[0], head[1], open_body, body_len < sizeof open_body ? body_len : sizeof open_body);
      head_n = 0;
    }
  }
  return 0;
}

static void new_session(void) {
  session = port->session;
  head_n = 0;
  for (uint32_t i = 0; i < 256; i++) {
    slot[i] = refuse[i] = 0;
    conn_t *c = &conns[i];
    if (c->state == WAITING || (c->state == FREE && c->close_owed)) drop(c); /* nobody here knows it either */
    else if (c->state == TAKEN) { c->ended = 1; c->stale = 1; c->credit = 0; }
  }
  for (uint32_t i = 0; i < port_n; i++) ports[i].announced = 0;
}

void qsock_init(qport_t *p) {
  port = p;
  p->other = from_host;
  p->other_ctx = 0;
}
uint32_t qsock_faults(void) { return faults; }

extern qport_t qlink_board_port; /* the board's one port (qlink_sruart.c) */

void osnet_poll(void) {
  if (!port) qsock_init(&qlink_board_port);
  qport_poll(port);
  if (port->session != session) new_session();
  if (!session) return;
  for (uint32_t i = 0; i < port_n; i++) {
    port_t *l = &ports[i];
    uint8_t body[2] = {(uint8_t)l->port, (uint8_t)(l->port >> 8)};
    if (l->gone) {
      if (!l->announced || emit(QSOCK_UNLISTEN, 0, body, 2)) { ports[i--] = ports[--port_n]; }
    } else if (!l->announced) {
      l->announced = (uint8_t)emit(QSOCK_LISTEN, 0, body, 2);
    }
  }
  for (uint32_t i = 1; i < 256; i++) {
    conn_t *c = &conns[i];
    if (refuse[i] && emit(QSOCK_CLOSE, (uint8_t)i, 0, 0)) refuse[i] = 0;
    if (c->close_owed) {
      if (emit(QSOCK_CLOSE, c->wire, 0, 0)) { slot[c->wire] = 0; drop(c); }
    } else if (c->state != FREE && !c->ended && c->credit &&
               (c->credit >= QSOCK_WINDOW / 4 || c->head == c->tail)) {
      /* Credits go back when a quarter of the window is owed or the buffer
       * is empty: often enough that the host never waits on a reader that
       * keeps up, seldom enough that they are not most of the traffic. */
      uint8_t body[2] = {(uint8_t)c->credit, (uint8_t)(c->credit >> 8)};
      if (emit(QSOCK_CREDIT, c->wire, body, 2)) c->credit = 0;
    }
  }
}

int osnet_listen(uint16_t number, const char **why) {
  osnet_poll();
  for (uint32_t i = 0; i < port_n; i++)
    if (ports[i].port == number && !ports[i].gone) { *why = "Address already in use"; return -1; }
  if (port_n == port_cap) {
    uint32_t cap = port_cap ? port_cap * 2 : 4;
    port_t *grown = ports ? buddy_realloc(ports, cap * sizeof *grown) : buddy_alloc(cap * sizeof *grown);
    if (!grown) { *why = "Cannot allocate memory"; return -1; }
    ports = grown;
    port_cap = cap;
  }
  ports[port_n++] = (port_t){number, 0, 0};
  osnet_poll();
  return 0;
}

void osnet_unlisten(uint16_t number) {
  for (uint32_t i = 0; i < port_n; i++)
    if (ports[i].port == number) ports[i].gone = 1;
  for (uint32_t i = 1; i < 256; i++)
    if (conns[i].state == WAITING && conns[i].port == number) { conns[i].state = FREE; conns[i].close_owed = 1; }
  osnet_poll();
}

static conn_t *oldest(uint16_t number) {
  conn_t *best = 0;
  for (uint32_t i = 1; i < 256; i++)
    if (conns[i].state == WAITING && conns[i].port == number && (!best || (int32_t)(conns[i].order - best->order) < 0)) best = &conns[i];
  return best;
}

int osnet_waiting(uint16_t number) {
  osnet_poll();
  return oldest(number) != 0;
}

int osnet_accept(uint16_t number, char *peer, uint32_t cap) {
  osnet_poll();
  conn_t *c = oldest(number);
  if (!c) return -1;
  c->state = TAKEN;
  uint32_t k = 0;
  for (; c->peer[k] && k + 1 < cap; k++) peer[k] = c->peer[k];
  if (cap) peer[k] = 0;
  return (int)(c - conns);
}

static conn_t *taken(int id) { return id > 0 && id < 256 && conns[id].state == TAKEN ? &conns[id] : 0; }

int osnet_readable(int id) {
  osnet_poll();
  conn_t *c = taken(id);
  return !c || c->head != c->tail || c->ended;
}

int osnet_read(int id, uint8_t *into, uint32_t max) {
  osnet_poll();
  conn_t *c = taken(id);
  if (!c) return -1;
  uint32_t k = 0;
  while (k < max && c->tail != c->head) into[k++] = c->rx[c->tail++ % QSOCK_WINDOW];
  if (!k) return c->ended ? -1 : 0;
  if (!c->ended) c->credit = (uint16_t)(c->credit + k);
  osnet_poll();
  return (int)k;
}

int osnet_writable(int id) {
  osnet_poll();
  conn_t *c = taken(id);
  return !c || c->stale || c->aborted || (c->send_room && qport_session(port) && qlink_can_send(&port->link));
}

int osnet_write(int id, const uint8_t *from, uint32_t n) {
  osnet_poll();
  conn_t *c = taken(id);
  if (!c || c->stale || c->aborted) return -1;
  if (n > c->send_room) n = c->send_room;
  uint32_t sent = 0;
  while (sent < n) {
    uint32_t k = n - sent > QSOCK_CHUNK ? QSOCK_CHUNK : n - sent;
    if (!emit(QSOCK_DATA, c->wire, from + sent, k)) break;
    c->send_room -= k;
    sent += k;
  }
  return (int)sent;
}

void osnet_close(int id) {
  conn_t *c = taken(id);
  if (!c) return;
  if (c->stale) drop(c);
  else { c->state = FREE; c->close_owed = 1; }
  osnet_poll();
}

uint64_t osnet_epoch_ms(void) {
  osnet_poll(); /* binds the port on the first call, whichever call that is */
  char digits[24];
  uint32_t n = qport_clock(port, digits, sizeof digits);
  uint64_t v = 0;
  for (uint32_t i = 0; i < n; i++) v = v * 10 + (uint64_t)(digits[i] - '0');
  return v;
}

int osnet_random(uint8_t *out, uint32_t n) {
  osnet_poll();
  return csprng_read(out, n);
}

/* What stops a write, for a traced build: 1 no session, 2 the link's window is full. */
int osnet_trace(void) { return (qport_session(port) ? 0 : 1) | (qlink_can_send(&port->link) ? 0 : 2) | (port->ready ? 0 : 4) | (port->session ? 0 : 8); }
