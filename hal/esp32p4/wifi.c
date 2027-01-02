/* wifi.c -- see wifi.h.
 *
 * The messages are Espressif's esp_hosted_rpc.proto (host component
 * 2.12.11, which is what configured this board's C6 before). Only the
 * fields used are written; a protobuf reader skips what it does not know,
 * so the answers are read the same way.
 */
#include "wifi.h"
#include "hosted.h"
#include "p4.h"

/* ---- protobuf, as much as these messages need ----------------------------- */
typedef struct { uint8_t *at; uint32_t n, cap; } pb_t;

static void pb_byte(pb_t *b, uint8_t v) { if (b->n < b->cap) b->at[b->n] = v; b->n++; }
static void pb_varint(pb_t *b, uint64_t v) {
  while (v >= 0x80) { pb_byte(b, (uint8_t)(v | 0x80)); v >>= 7; }
  pb_byte(b, (uint8_t)v);
}
static void pb_int(pb_t *b, uint32_t field, int64_t v) { pb_varint(b, (uint64_t)field << 3); pb_varint(b, (uint64_t)v); }
static void pb_bytes(pb_t *b, uint32_t field, const uint8_t *p, uint32_t n) {
  pb_varint(b, (uint64_t)field << 3 | 2);
  pb_varint(b, n);
  for (uint32_t i = 0; i < n; i++) pb_byte(b, p[i]);
}

/* The first field numbered `field` in a message: a varint's value, or a
 * length-delimited field's bytes. 1 found, 0 absent from a well-formed
 * message, -1 the message is malformed (the two are different answers: an
 * absent result code means success, a broken message means nothing). */
static int pb_find(const uint8_t *m, uint32_t n, uint32_t field, uint64_t *value, const uint8_t **bytes, uint32_t *len) {
  uint32_t i = 0;
  while (i < n) {
    uint64_t key = 0, v = 0;
    unsigned shift = 0;
    for (;;) { if (i >= n || shift > 63) return -1; uint8_t c = m[i++]; key |= (uint64_t)(c & 127) << shift; shift += 7; if (!(c & 128)) break; }
    uint32_t type = (uint32_t)key & 7, number = (uint32_t)(key >> 3);
    if (type == 0) {
      shift = 0;
      for (;;) { if (i >= n || shift > 63) return -1; uint8_t c = m[i++]; v |= (uint64_t)(c & 127) << shift; shift += 7; if (!(c & 128)) break; }
      if (number == field) { if (value) *value = v; return 1; }
    } else if (type == 2) {
      shift = 0;
      for (;;) { if (i >= n || shift > 31) return -1; uint8_t c = m[i++]; v |= (uint64_t)(c & 127) << shift; shift += 7; if (!(c & 128)) break; }
      if (v > n - i) return -1;
      if (number == field) { if (bytes) *bytes = m + i; if (len) *len = (uint32_t)v; return 1; }
      i += (uint32_t)v;
    } else if (type == 5) { if (n - i < 4) return -1; i += 4; }
    else if (type == 1) { if (n - i < 8) return -1; i += 8; }
    else return -1;
  }
  return 0;
}

/* ---- the RPC -------------------------------------------------------------- */
enum {
  REQ = 1, RESP = 2, EVENT = 3,
  REQ_GET_MAC = 257, REQ_SET_MODE = 260, REQ_WIFI_SET_PS = 270, REQ_WIFI_INIT = 278, REQ_WIFI_START = 280, REQ_WIFI_CONNECT = 282,
  REQ_WIFI_SET_CONFIG = 284, REQ_WIFI_SET_STORAGE = 313, RESP_OFFSET = 256,
  EVENT_ESP_INIT = 769, EVENT_HEARTBEAT = 770, EVENT_NO_ARGS = 773, EVENT_STA_CONNECTED = 775, EVENT_STA_DISCONNECTED = 776,
  /* esp_wifi's event numbers, as Event_WifiEventNoArgs carries them */
  WIFI_EVENT_STA_START = 2, WIFI_EVENT_STA_STOP = 3,
};

static int state;
static uint32_t reason, uid;
static uint8_t mac[6];
/* the answer being waited for */
static uint32_t want_id;
static int got, answer_cut;
static uint8_t answer[256];
static uint32_t answer_n;
/* a message the C6 split over several frames */
static uint8_t whole[2048];
static uint32_t whole_n;

static void event(uint32_t id, const uint8_t *body, uint32_t n) {
  if (id == EVENT_STA_CONNECTED) {
    state = WIFI_UP;
    reason = 0;
  } else if (id == EVENT_STA_DISCONNECTED) {
    const uint8_t *d;
    uint32_t dn;
    uint64_t r = 0;
    if (pb_find(body, n, 2, 0, &d, &dn) > 0) pb_find(d, dn, 4, &r, 0, 0);
    reason = (uint32_t)r;
    if (state == WIFI_UP || state == WIFI_JOINING) state = WIFI_DOWN;
  }
}

/* One RPC message from the C6: an answer to keep, or an event. */
static void message(const uint8_t *m, uint32_t n) {
  /* the envelope: 01 len16 name, 02 len16 protobuf */
  if (n < 3 || m[0] != 1) return;
  uint32_t name = m[1] | (uint32_t)m[2] << 8;
  if (3 + name + 3 > n || m[3 + name] != 2) return;
  uint32_t len = m[4 + name] | (uint32_t)m[5 + name] << 8;
  const uint8_t *p = m + 6 + name;
  if (len > n - 6 - name) return;
  uint64_t type = 0, id = 0;
  if (pb_find(p, len, 1, &type, 0, 0) <= 0 || pb_find(p, len, 2, &id, 0, 0) <= 0) return;
  const uint8_t *body = 0;
  uint32_t body_n = 0;
  if (pb_find(p, len, (uint32_t)id, 0, &body, &body_n) < 0) return; /* an empty body is absent, and that is fine; a broken message is no message */
  if (type == EVENT) event((uint32_t)id, body, body_n);
  else if (type == RESP && id == want_id) {
    /* The answer to this request, not a late one to an earlier request of
     * the same kind: firmware that echoes the request's number (field 3)
     * must echo this one's. Firmware that leaves it out is taken on the id. */
    uint64_t echoed = 0;
    if (pb_find(p, len, 3, &echoed, 0, 0) > 0 && echoed && (uint32_t)echoed != uid) return;
    answer_cut = body_n > sizeof answer;
    answer_n = answer_cut ? (uint32_t)sizeof answer : body_n;
    for (uint32_t i = 0; i < answer_n; i++) answer[i] = body[i];
    got = 1;
  }
}

int wifi_poll(void (*frame)(const uint8_t *bytes, uint32_t n)) {
  /* Limit one receive turn even if the peer never stops sending.
   * whole_n survives across turns, including partial RPC replies. */
  for (unsigned budget = 8; budget; --budget) {
    uint8_t type, flags;
    const uint8_t *p;
    uint32_t n;
    int r = hosted_receive(&type, &flags, &p, &n);
    if (r <= 0) return r;
    if (type == HOSTED_STA) { if (frame) frame(p, n); continue; }
    if (type != HOSTED_SERIAL) continue;
    if (whole_n + n > sizeof whole) { whole_n = 0; continue; } /* longer than anything asked for here */
    for (uint32_t i = 0; i < n; i++) whole[whole_n + i] = p[i];
    whole_n += n;
    if (flags & 1) continue; /* more fragments follow */
    message(whole, whole_n);
    whole_n = 0;
  }
  return 1; /* budget spent */
}

/* Send request `id` with `body` and wait for its answer: the `resp` code
 * the C6 put in field `resp_field`, or -1 with a line printed. */
static int request(uint32_t id, const uint8_t *body, uint32_t body_n, uint32_t resp_field, const char *what) {
  static uint8_t out[512];
  static const char name[] = "RPCRsp";
  uint8_t inner[400];
  pb_t m = {inner, 0, sizeof inner};
  pb_int(&m, 1, REQ);
  pb_int(&m, 2, id);
  pb_int(&m, 3, ++uid);
  pb_bytes(&m, id, body, body_n);
  if (m.n > sizeof inner) { p4_puts("wifi: request too long: "); p4_puts(what); p4_puts("\n"); return -1; }
  uint32_t n = 0;
  out[n++] = 1; out[n++] = 6; out[n++] = 0;
  for (int i = 0; i < 6; i++) out[n++] = (uint8_t)name[i];
  out[n++] = 2; out[n++] = (uint8_t)m.n; out[n++] = (uint8_t)(m.n >> 8);
  for (uint32_t i = 0; i < m.n; i++) out[n++] = inner[i];
  want_id = id + RESP_OFFSET;
  got = 0;
  uint64_t end = p4_now_us() + 10000000;
  int sent = 0;
  while (!got) {
    if (!sent) {
      sent = hosted_send(HOSTED_SERIAL, 0, out, n);
      if (sent < 0) { p4_puts("wifi: the link failed sending "); p4_puts(what); p4_puts("\n"); break; }
    }
    p4_waiting();
    if (wifi_poll(0) < 0) { p4_puts("wifi: the link failed waiting for "); p4_puts(what); p4_puts("\n"); break; }
    if (p4_now_us() > end) { p4_puts("wifi: no answer to "); p4_puts(what); p4_puts("\n"); break; }
  }
  int answered = got;
  want_id = 0;
  /* the request may have carried the passphrase: no copy stays here */
  for (unsigned i = 0; i < sizeof out; i++) out[i] = 0;
  for (unsigned i = 0; i < sizeof inner; i++) inner[i] = 0;
  if (!answered) return -1;
  uint64_t resp = 0;
  /* absent from a whole, well-formed answer means 0, success; a cut or broken answer says nothing */
  if (answer_cut || pb_find(answer, answer_n, resp_field, &resp, 0, 0) < 0) {
    p4_puts("wifi: the answer to "); p4_puts(what); p4_puts(answer_cut ? " is longer than the 256 bytes kept for one\n" : " is not a well-formed message\n");
    return -1;
  }
  if ((uint32_t)resp) { p4_puts("wifi: "); p4_puts(what); p4_puts(" was refused, code "); p4_hex((uint32_t)resp); p4_puts("\n"); return -1; }
  return 0;
}

int wifi_start(const uint8_t *ssid, uint32_t ssid_len, const uint8_t *passphrase, uint32_t passphrase_len) {
  state = WIFI_DOWN;
  reason = 0;
  whole_n = 0;
  if (ssid_len < 1 || ssid_len > 32 || passphrase_len > 64) { p4_puts("wifi: the network name must be 1..32 bytes and the passphrase at most 64\n"); return -1; }
  if (hosted_start()) return -2;
#ifndef HOSTED_DIVIDER
#define HOSTED_DIVIDER 2
#endif
#ifndef HOSTED_LINES
#define HOSTED_LINES 1
#endif
#ifndef HOSTED_SLOW
  /* 20 MHz on one data line: within default-speed SDIO timing, so no
   * high-speed switch on either side. Four lines work since hosted.c sets
   * the controller's hold register (2 January 2027; -DHOSTED_LINES=4), but
   * page times did not change, so one line stays the default until a
   * longer run says otherwise. On failure the link stays slow. */
  if (hosted_speed(HOSTED_DIVIDER, HOSTED_LINES == 4)) p4_puts("wifi: the fast bus setting failed; staying at 400 kHz\n");
#endif
  uint8_t body[200];
  pb_t b;

  /* esp_wifi_init: the C6 firmware's own defaults (slave/sdkconfig.defaults.esp32c6),
   * with NVS off so nothing about the network is written to its flash */
  uint8_t cfg[96];
  pb_t c = {cfg, 0, sizeof cfg};
  pb_int(&c, 1, 10);          /* static_rx_buf_num */
  pb_int(&c, 2, 32);          /* dynamic_rx_buf_num */
  pb_int(&c, 3, 1);           /* tx_buf_type: dynamic */
  pb_int(&c, 5, 32);          /* dynamic_tx_buf_num */
  pb_int(&c, 8, 1);           /* ampdu_rx_enable */
  pb_int(&c, 9, 1);           /* ampdu_tx_enable */
  pb_int(&c, 11, 0);          /* nvs_enable */
  pb_int(&c, 13, 6);          /* rx_ba_win */
  pb_int(&c, 15, 752);        /* beacon_max_len */
  pb_int(&c, 16, 32);         /* mgmt_sbuf_num */
  pb_int(&c, 17, 1);          /* feature_caps: WPA3-SAE */
  pb_int(&c, 18, 1);          /* sta_disconnected_pm */
  pb_int(&c, 19, 7);          /* espnow_max_encrypt_num */
  pb_int(&c, 20, 0x1F2F3F4F); /* magic */
  pb_int(&c, 22, 5);          /* rx_mgmt_buf_num */
  pb_int(&c, 23, 3);          /* tx_hetb_queue_num */
  b = (pb_t){body, 0, sizeof body};
  pb_bytes(&b, 1, cfg, c.n);
  if (request(REQ_WIFI_INIT, body, b.n, 1, "wifi init")) return -3;

  b = (pb_t){body, 0, sizeof body};
  pb_int(&b, 1, 1); /* WIFI_STORAGE_RAM */
  if (request(REQ_WIFI_SET_STORAGE, body, b.n, 1, "set storage")) return -4;

  b = (pb_t){body, 0, sizeof body};
  pb_int(&b, 1, 1); /* WIFI_MODE_STA */
  if (request(REQ_SET_MODE, body, b.n, 1, "set mode")) return -5;

  uint8_t sta[128];
  pb_t s = {sta, 0, sizeof sta};
  pb_bytes(&s, 1, ssid, ssid_len);
  pb_bytes(&s, 2, passphrase, passphrase_len);
  /* Sub-messages the C6 firmware reads: sent present, since firmware older
   * than the reference may not check for their absence. */
  uint8_t sub[16];
  pb_t t = {sub, 0, sizeof sub};
  pb_int(&t, 1, -127);       /* threshold.rssi: any signal */
  pb_bytes(&s, 9, sub, t.n);
  t = (pb_t){sub, 0, sizeof sub};
  pb_int(&t, 1, 1);          /* pmf_cfg.capable */
  pb_bytes(&s, 10, sub, t.n);
  uint8_t wrap[140];
  pb_t w = {wrap, 0, sizeof wrap};
  pb_bytes(&w, 2, sta, s.n); /* wifi_config.sta */
  b = (pb_t){body, 0, sizeof body};
  pb_int(&b, 1, 0);          /* WIFI_IF_STA */
  pb_bytes(&b, 2, wrap, w.n);
  int r = request(REQ_WIFI_SET_CONFIG, body, b.n, 1, "set config");
  /* The passphrase has gone to the C6: the working copies made on the way
   * are cleared (here, in request, and the link's frame buffers). The
   * caller's own copy is the caller's: a kernel keeps it to join again. */
  for (unsigned i = 0; i < sizeof sta; i++) sta[i] = 0;
  for (unsigned i = 0; i < sizeof wrap; i++) wrap[i] = 0;
  for (unsigned i = 0; i < sizeof body; i++) body[i] = 0;
  hosted_forget();
  if (r) return -6;

  if (request(REQ_WIFI_START, body, 0, 1, "wifi start")) return -7;

  b = (pb_t){body, 0, sizeof body};
  pb_int(&b, 1, 0); /* WIFI_IF_STA: the firmware passes this straight to esp_wifi_get_mac (1 is the access point's address, which no network accepts frames from) */
  if (request(REQ_GET_MAC, body, b.n, 2, "get mac")) return -8;
  const uint8_t *m;
  uint32_t mn;
  if (pb_find(answer, answer_n, 1, 0, &m, &mn) <= 0) { p4_puts("wifi: the C6 gave no MAC address\n"); return -8; }
  if (mn == 6) for (int i = 0; i < 6; i++) mac[i] = m[i];
  else if (mn >= 17) {
    /* older firmware answers in text, aa:bb:cc:dd:ee:ff */
    for (int i = 0; i < 6; i++) {
      uint8_t v = 0;
      for (int k = 0; k < 2; k++) {
        uint8_t ch = m[3 * i + k];
        v = (uint8_t)(v << 4 | (ch >= 'a' ? ch - 'a' + 10 : ch >= 'A' ? ch - 'A' + 10 : ch - '0'));
      }
      mac[i] = v;
    }
  } else { p4_puts("wifi: the C6's MAC address has an unknown form\n"); return -8; }

  /* a server answers at once: no modem sleep between beacons */
  b = (pb_t){body, 0, sizeof body};
  pb_int(&b, 1, 0); /* WIFI_PS_NONE */
  if (request(REQ_WIFI_SET_PS, body, b.n, 1, "set power save")) return -10;

  state = WIFI_JOINING;
  if (request(REQ_WIFI_CONNECT, body, 0, 1, "connect")) { state = WIFI_DOWN; return -9; }
  return 0;
}

int wifi_state(void) { return state; }
uint32_t wifi_reason(void) { return reason; }
const uint8_t *wifi_mac(void) { return mac; }
int wifi_send(const uint8_t *bytes, uint32_t n) { return hosted_send(HOSTED_STA, 0, bytes, n); }
