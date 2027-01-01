/* mdns.inc -- answer for one name and one HTTP service on the local link.
 *
 * Intent: a machine on the same network finds the board without knowing
 * the address DHCP gave it. After net_mdns("logbook", 6700) the board is
 * `logbook.local` (multicast DNS, RFC 6762) and shows up to a browser of
 * `_http._tcp` services (DNS-SD, RFC 6763) as "logbook" on port 6700.
 *
 * Owns: the five records below, the announcements after an address is
 * bound, the answers to questions about them, and the group membership
 * (IGMPv2) that lets a snooping switch or access point pass the questions.
 *
 *   _services._dns-sd._udp.local  PTR  _http._tcp.local
 *   _http._tcp.local              PTR  NAME._http._tcp.local
 *   NAME._http._tcp.local         SRV  0 0 PORT NAME.local
 *   NAME._http._tcp.local         TXT  "path=/"
 *   NAME.local                    A    the bound address
 *   NAME.local                    NSEC "A is all there is" (so a question
 *                                      for an IPv6 address is answered
 *                                      "none" at once, not waited out)
 *
 * Not here, and a peer may notice each:
 * - No probing and no conflict handling (RFC 6762 section 8). Two machines
 *   given the same name both answer. Choose a name nothing else uses.
 * - No known-answer suppression and no random delay before an answer to a
 *   shared record: every matching question is answered at once.
 * - No goodbye when the link goes: the records age out (120 s for the
 *   address).
 * - Membership reports carry no Router Alert option.
 * - Questions in a truncated message's follow-ups are read one message at
 *   a time.
 *
 * Bounds: NAME is one DNS label, so 1 to 63 bytes (net_mdns refuses
 * others); it is compared without regard to ASCII case. A message is read
 * within the bytes the UDP header gives and a compressed name may only
 * point backwards, so reading one always ends.
 */
#define MDNS_GROUP 0xe00000fbu /* 224.0.0.251 */
enum { MDNS_PORT = 5353, MDNS_TTL_HOST = 120, MDNS_TTL_OTHER = 4500 };
/* the records, as bits of a set */
enum { R_TYPES = 1, R_PTR = 2, R_SRV = 4, R_TXT = 8, R_A = 16, R_NSEC = 32 };
static const uint8_t mdns_mac[6] = {0x01, 0x00, 0x5e, 0x00, 0x00, 0xfb};
static struct {
  const char *name;   /* 0: nothing is announced or answered */
  uint32_t name_len;
  uint16_t port;
  uint32_t said_for;  /* the address the announcements were for */
  uint32_t left, at;  /* announcements still to send, and when the last went */
} md;

int net_mdns(const char *name, uint16_t port) {
  uint32_t n = 0;
  if (!name) { md.name = 0; return 1; }
  while (name[n]) {
    if (name[n] == '.' || n == 63) return 0;
    n++;
  }
  if (!n) return 0;
  md.name = name;
  md.name_len = n;
  md.port = port;
  md.said_for = 0;
  return 1;
}

static uint8_t lower(uint8_t c) { return c >= 'A' && c <= 'Z' ? (uint8_t)(c + 32) : c; }

/* ---- writing --------------------------------------------------------------- */
static uint8_t *label(uint8_t *w, const char *text, uint32_t n) {
  *w++ = (uint8_t)n;
  for (uint32_t i = 0; i < n; i++) *w++ = (uint8_t)text[i];
  return w;
}
static uint8_t *labels(uint8_t *w, const char *dotted) {
  while (*dotted) {
    uint32_t n = 0;
    while (dotted[n] && dotted[n] != '.') n++;
    w = label(w, dotted, n);
    dotted += n;
    if (*dotted == '.') dotted++;
  }
  return w;
}
static uint8_t *name_host(uint8_t *w) { w = label(w, md.name, md.name_len); w = labels(w, "local"); *w++ = 0; return w; }
static uint8_t *name_type(uint8_t *w) { w = labels(w, "_http._tcp.local"); *w++ = 0; return w; }
static uint8_t *name_instance(uint8_t *w) { w = label(w, md.name, md.name_len); return name_type(w); }
static uint8_t *name_types(uint8_t *w) { w = labels(w, "_services._dns-sd._udp.local"); *w++ = 0; return w; }

/* type, class, time to live, and room for the data's length; the data
 * follows and mdns_close writes the length. `unique` sets the cache-flush
 * bit: this machine is the only one that may hold the record. */
static uint8_t *mdns_open(uint8_t *w, uint16_t type, int unique, uint32_t ttl) {
  wr16(w, type);
  wr16(w + 2, unique ? 0x8001 : 1);
  wr32(w + 4, ttl);
  return w + 10;
}
static uint8_t *mdns_close(uint8_t *data, uint8_t *end) { wr16(data - 2, (uint32_t)(end - data)); return end; }

static uint8_t *record(uint8_t *w, int which, uint32_t ttl_cap) {
  uint32_t host_ttl = MDNS_TTL_HOST < ttl_cap ? MDNS_TTL_HOST : ttl_cap;
  uint32_t other_ttl = MDNS_TTL_OTHER < ttl_cap ? MDNS_TTL_OTHER : ttl_cap;
  uint8_t *d;
  switch (which) {
  case R_TYPES: w = name_types(w); d = mdns_open(w, 12, 0, other_ttl); return mdns_close(d, name_type(d));
  case R_PTR: w = name_type(w); d = mdns_open(w, 12, 0, other_ttl); return mdns_close(d, name_instance(d));
  case R_SRV:
    w = name_instance(w); d = mdns_open(w, 33, 1, host_ttl);
    wr16(d, 0); wr16(d + 2, 0); wr16(d + 4, md.port);
    return mdns_close(d, name_host(d + 6));
  case R_TXT: w = name_instance(w); d = mdns_open(w, 16, 1, other_ttl); return mdns_close(d, label(d, "path=/", 6));
  case R_A: w = name_host(w); d = mdns_open(w, 1, 1, host_ttl); wr32(d, ip); return mdns_close(d, d + 4);
  default: { /* R_NSEC: window 0, one byte of types, the bit for A (type 1) */
    w = name_host(w); d = mdns_open(w, 47, 1, host_ttl);
    uint8_t *e = name_host(d);
    *e++ = 0; *e++ = 1; *e++ = 0x40;
    return mdns_close(d, e);
  }
  }
}

/* One response: `answers` then `extras` (records a peer will ask for
 * next). `question`, when given, is repeated first, as a resolver that is
 * not an mDNS one expects. */
static void mdns_send(const uint8_t *to_mac, uint32_t to, uint16_t to_port, uint16_t id, int answers, int extras,
                      const uint8_t *question, uint32_t question_n, uint32_t ttl_cap) {
  uint8_t *u = out + ETH + IPH, *m = u + UDPH, *w = m + 12;
  uint32_t counts[2] = {0, 0};
  extras &= ~answers;
  wr16(m, id); wr16(m + 2, 0x8400); /* a response, authoritative */
  wr16(m + 4, question ? 1 : 0);
  if (question) { copy(w, question, question_n); w += question_n; }
  for (int part = 0; part < 2; part++)
    for (int which = R_TYPES; which <= R_NSEC; which <<= 1)
      if ((part ? extras : answers) & which) { w = record(w, which, ttl_cap); counts[part]++; }
  wr16(m + 6, counts[0]); wr16(m + 8, 0); wr16(m + 10, counts[1]);
  uint32_t n = (uint32_t)(w - u);
  wr16(u, MDNS_PORT); wr16(u + 2, to_port); wr16(u + 4, n); wr16(u + 6, 0);
  uint16_t ck = fold(sum(u, n, (ip >> 16) + (ip & 65535) + (to >> 16) + (to & 65535) + 17 + n));
  wr16(u + 6, ck ? ck : 65535);
  ip_ttl = 255; /* RFC 6762 section 11 */
  if (ip_send(to_mac, ip, to, 17, n)) net_stats.mdns_out++;
  ip_ttl = 64;
}

/* IGMPv2 membership report for the mDNS group, sent to the group. */
static void igmp_report(void) {
  uint8_t *g = out + ETH + IPH;
  g[0] = 0x16; g[1] = 0; wr16(g + 2, 0); wr32(g + 4, MDNS_GROUP);
  wr16(g + 2, fold(sum(g, 8, 0)));
  ip_ttl = 1;
  ip_send(mdns_mac, ip, MDNS_GROUP, 2, 8);
  ip_ttl = 64;
}
/* A router asking who is in which group (type 0x11), of everyone or of
 * the mDNS group. */
static void igmp_input(const uint8_t *g, uint32_t n) {
  if (!md.name || n < 8 || g[0] != 0x11 || fold(sum(g, n, 0))) return;
  uint32_t group = rd32(g + 4);
  if (!group || group == MDNS_GROUP) igmp_report();
}

/* ---- reading --------------------------------------------------------------- */
/* Does the name at m[at] spell `first` (one label, or none when
 * first_n is 0) followed by the dotted `rest`? *after is where the
 * question's type starts. -1: the message is malformed. */
static int name_is(const uint8_t *m, uint32_t n, uint32_t at, const char *first, uint32_t first_n, const char *rest,
                   uint32_t *after) {
  int same = 1, jumped = 0;
  uint32_t limit = at; /* a pointer must lead to before where reading began */
  for (;;) {
    if (at >= n) return -1;
    uint32_t len = m[at];
    if ((len & 0xc0) == 0xc0) {
      if (at + 2 > n) return -1;
      uint32_t target = (len & 0x3fu) << 8 | m[at + 1];
      if (!jumped) *after = at + 2;
      if (target >= limit) return -1;
      jumped = 1;
      at = limit = target;
      continue;
    }
    if (len & 0xc0) return -1;
    if (at + 1 + len > n) return -1;
    if (!len) {
      if (!jumped) *after = at + 1;
      return same && !first_n && !*rest;
    }
    const uint8_t *text = m + at + 1;
    if (first_n) {
      if (len != first_n) same = 0;
      else for (uint32_t i = 0; i < len; i++) if (lower(text[i]) != lower((uint8_t)first[i])) same = 0;
      first_n = 0;
    } else {
      uint32_t k = 0;
      while (rest[k] && rest[k] != '.') k++;
      if (len != k) same = 0;
      else for (uint32_t i = 0; i < len; i++) if (lower(text[i]) != lower((uint8_t)rest[i])) same = 0;
      if (same) { rest += k; if (*rest == '.') rest++; }
    }
    at += 1 + len;
  }
}

static void mdns_input(const uint8_t *f, uint32_t from, const uint8_t *u, uint32_t len) {
  uint32_t ulen = rd16(u + 4);
  if (!md.name || ulen < UDPH + 12 || ulen > len) return;
  const uint8_t *m = u + UDPH;
  uint32_t n = ulen - UDPH, questions = rd16(m + 4), at = 12;
  if (m[2] & 0xf8) return; /* a response, or not a standard query */
  net_stats.mdns_in++;
  uint16_t from_port = rd16(u);
  int answers = 0, extras = 0, direct = from_port != MDNS_PORT;
  uint32_t first_end = 0;
  for (uint32_t q = 0; q < questions; q++) {
    uint32_t after = 0;
    int host_q = name_is(m, n, at, md.name, md.name_len, "local", &after);
    if (host_q < 0 || after + 4 > n) return;
    uint32_t ignored;
    int type_q = name_is(m, n, at, 0, 0, "_http._tcp.local", &ignored);
    int instance_q = name_is(m, n, at, md.name, md.name_len, "_http._tcp.local", &ignored);
    int types_q = name_is(m, n, at, 0, 0, "_services._dns-sd._udp.local", &ignored);
    uint32_t type = rd16(m + after), class = rd16(m + after + 2);
    at = after + 4;
    if (!q) first_end = at;
    if ((class & 0x7fff) != 1 && (class & 0x7fff) != 255) continue;
    if (class & 0x8000) direct = 1; /* the asker wants the answer sent to it alone */
    int any = type == 255;
    if (host_q) {
      if (type == 1 || any) { answers |= R_A; extras |= R_NSEC; }
      else answers |= R_NSEC; /* the name is here and has no such record */
    }
    if (type_q && (type == 12 || any)) { answers |= R_PTR; extras |= R_SRV | R_TXT | R_A | R_NSEC; }
    if (instance_q) {
      if (type == 33 || any) { answers |= R_SRV; extras |= R_A | R_NSEC; }
      if (type == 16 || any) answers |= R_TXT;
    }
    if (types_q && (type == 12 || any)) answers |= R_TYPES;
  }
  if (!answers) return;
  uint8_t to_mac[6];
  copy(to_mac, f + 6, 6);
  if (from_port != MDNS_PORT) {
    /* an ordinary resolver: its id, its question, and lives short enough
     * that it does not keep what it cannot keep fresh (RFC 6762 6.7) */
    uint8_t question[260];
    int echo = questions == 1 && first_end - 12 <= sizeof question;
    if (echo) copy(question, m + 12, first_end - 12);
    mdns_send(to_mac, from, from_port, rd16(m), answers, extras, echo ? question : 0, first_end - 12, 10);
  } else if (direct) {
    mdns_send(to_mac, from, MDNS_PORT, 0, answers, extras, 0, 0, 0xffffffffu);
  } else {
    mdns_send(mdns_mac, MDNS_GROUP, MDNS_PORT, 0, answers, extras, 0, 0, 0xffffffffu);
  }
}

/* Two announcements a second apart once an address is bound (RFC 6762
 * section 8.3 asks for at least two), each after a membership report. */
static void mdns_tick(void) {
  if (!md.name || !ip) return;
  if (md.said_for != ip) { md.said_for = ip; md.left = 2; md.at = host.now_ms() - 1000; }
  if (!md.left || !since(md.at, 1000)) return;
  md.at = host.now_ms();
  md.left--;
  igmp_report();
  mdns_send(mdns_mac, MDNS_GROUP, MDNS_PORT, 0, R_TYPES | R_PTR | R_SRV | R_TXT | R_A | R_NSEC, 0, 0, 0, 0xffffffffu);
}
