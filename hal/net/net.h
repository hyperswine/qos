/* net.h -- a small IPv4 host for a board with an Ethernet-shaped link.
 *
 * Intent: give QOS's hosted primitives (hal/os/osnet.h) a real network on
 * a board whose driver hands Ethernet frames up and down, such as the
 * ESP32-P4's Wi-Fi station. It answers ARP and ping, gets its address by
 * DHCP, and serves TCP connections. It never opens one, because the
 * programs it carries only listen.
 *
 * Owns: the address, the listeners and every connection. It implements
 * osnet_listen, _unlisten, _accept, _waiting, _read, _readable, _write,
 * _writable and _close; the board supplies osnet_poll (which feeds
 * net_input and calls net_tick), osnet_epoch_ms and osnet_random.
 *
 * Not here: IPv6, fragments (dropped and counted), IP options beyond
 * skipping them, TCP options beyond MSS, out-of-order reassembly (the
 * sender resends), outgoing connections, DNS lookups (mdns.inc answers for
 * this host's own name; it asks nothing).
 *
 * Bounds: connections and listeners are limited by the host's allocator
 * alone. Each connection holds NET_RX_WINDOW bytes the program has not
 * read and NET_TX_BUFFER bytes the peer has not acknowledged, taken when
 * the peer completes the handshake (a connection still half open holds its
 * header only). A SYN with no memory for the header is not answered, and
 * the peer tries again; a handshake with no memory for the buffers is
 * reset.
 *
 * A host may also refuse connections before memory runs out (net_host_t
 * refuse): it is asked when a handshake completes, and what it answers is
 * sent to the peer in one segment with the closing FIN, from a connection
 * that takes no buffers and that the program never sees. This is for a
 * board whose program needs far more memory for a connection than the
 * stack does: the stack cannot know that, the board can.
 */
#ifndef QOS_NET_H
#define QOS_NET_H
#include <stdint.h>
void net_time_server(uint32_t peer); /* host-order IPv4, zero disables */
uint64_t net_epoch_ms(void); /* zero until first accepted SNTP reply */

#ifndef NET_RX_WINDOW
#define NET_RX_WINDOW 4380u /* three full segments */
#endif
/* The most a connection holds beside its two buffers. A board that gives
 * connections fixed blocks (hal/esp32p4/net-pool.h) sizes them from this;
 * net.c refuses to compile if its connection record outgrows it. */
#define NET_CONN_HEADER 512u
#ifndef NET_TX_BUFFER
#define NET_TX_BUFFER 5840u /* four full segments */
#endif

typedef struct {
  int (*send)(const uint8_t *frame, uint32_t n); /* 1 sent, 0 busy now, -1 failed */
  uint32_t (*now_ms)(void);                      /* any steady clock; wraps are handled */
  void *(*alloc)(uint32_t n);                    /* 0 when there is no memory */
  void (*free)(void *p);
  uint32_t (*entropy)(void);                     /* 32 bits a peer cannot guess, as far as the board can */
  /* Optional (0: never refuses). No room for another connection now: the
   * bytes to send the peer before closing, and how many; 0 when there is
   * room. The bytes must stay where they are and be the same each time. A
   * peer whose segments are smaller than the reply is reset instead. */
  const uint8_t *(*refuse)(uint32_t *n);
} net_host_t;

typedef struct {
  uint32_t syn_in, syn_repeat, frames_in, frames_out, send_busy, bad_checksum, fragments, not_for_us,
           arp_in, pings, dhcp_in, dhcp_out, tcp_in, tcp_out, resent, resets_out, refused_memory, accepted,
           mdns_in, mdns_out, refused_full;
} net_stats_t;
extern net_stats_t net_stats;

void net_init(const net_host_t *host); /* install callbacks before applications open listeners */
void net_start(const uint8_t mac[6]);
void net_input(const uint8_t *frame, uint32_t n);
void net_tick(void);
/* The address DHCP bound, host byte order; 0 until then. */
uint32_t net_address(void);
uint32_t net_gateway(void);
/* Be NAME.local on the link and advertise an HTTP service called NAME on
 * `port` (mdns.inc says which records and what is left out). NAME is one
 * DNS label, 1 to 63 bytes with no dot, and must stay valid: the pointer
 * is kept. 0 turns it off. Returns 0, changing nothing, for a name that
 * is not one label. */
int net_mdns(const char *name, uint16_t port);
/* The link went away: forget the address and reset every connection. */
void net_link_down(void);

/* Established, queued or accepted, until local close or reset. */
uint32_t net_outstanding(void);
#endif
