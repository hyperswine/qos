/* osnet.h -- what the hosted socket primitives (hal/os/os.c) need from a
 * board: TCP connections that somebody else accepts and carries.
 *
 * Intent:
 *   One interface, two boards. On the Spectre-SPU there is no network: a
 *   host accepts connections and carries their bytes over the UART link
 *   (hal/link/qlink_sock.c). On the ESP32-P4 a TCP stack over the C6's
 *   Wi-Fi does. Server programs see Os.listen, Os.accept, Os.read and
 *   Os.write either way.
 *
 * Nothing here waits. One thread calls it. */
#ifndef QOS_OSNET_H
#define QOS_OSNET_H
#include <stdint.h>

/* Service the link or the stack. Every other call does this first. */
void osnet_poll(void);
/* Ask for connections to a port. 0, or -1 with *why. */
int osnet_listen(uint16_t port, const char **why);
void osnet_unlisten(uint16_t port);
/* The oldest connection to the port not yet taken: its id (>= 0) and the
 * peer's address as text, or -1 when none waits. */
int osnet_accept(uint16_t port, char *peer, uint32_t cap);
int osnet_waiting(uint16_t port);
/* Bytes received: a count > 0, 0 when none has come yet, -1 at the end
 * (the peer closed and everything was read, or the connection is gone). */
int osnet_read(int conn, uint8_t *into, uint32_t max);
/* 1 when a read would return something other than 0 */
int osnet_readable(int conn);
/* Bytes taken: possibly fewer than n, 0 when none can be taken now, -1 when
 * the connection is gone. */
int osnet_write(int conn, const uint8_t *from, uint32_t n);
int osnet_writable(int conn);
void osnet_close(int conn);
/* Milliseconds since 1970 from whoever knows (the host, a time server), or 0. */
uint64_t osnet_epoch_ms(void);
/* n random bytes from the carrier's entropy source: 1, or 0 with out
 * untouched when it has none to give yet. */
int osnet_random(uint8_t *out, uint32_t n);
int osnet_trace(void); /* traced builds only */
#endif
