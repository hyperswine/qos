/* Intent: Plain-C hosted networking, pseudo-MMIO UART/CLINT, and device
 * discovery tier shared by the co-compiled POSIX HAL and QOS Portable
 * (qos/portable/haltab.c).
 * Invariant: no fpr.h types or V values; connections are 1..QOS_NET_MAXCONN
 * (0 invalid), writes never block (tail queued up to QOS_NET_TXCAP), and
 * errors return status codes rather than panicking. */
#ifndef QOS_NET_RAW_H
#define QOS_NET_RAW_H

#include <stdint.h>

#define QOS_NET_MAXCONN 1024        /* slots; static 8 KiB RX buffers */
#define QOS_NET_TXCAP   (256 * 1024) /* per-connection unsent tail cap */
#define QOS_UART_BASE   0x1000u
#define QOS_CLINT_BASE  0x2000u

/* Multi-connection poll-driven TCP listener on loopback:$FPR_PORT (default 8000). */
void qos_netraw_setup(void); /* idempotent; exits loudly on bind failure */
int64_t qos_netraw_poll(void);
int64_t qos_netraw_read(int64_t id, char *dst, uint64_t cap);
int64_t qos_netraw_write(int64_t id, const char *src, uint64_t len);
int64_t qos_netraw_close(int64_t id);

/* Pseudo-bus UART/CLINT register access: 0 = ok, -1 = unmapped. */
int qos_mmioraw_read(uint64_t addr, uint64_t *out);
int qos_mmioraw_write(uint64_t addr, uint64_t v);

/* Device discovery by name (uart, con0, clint, net, blk); 1 + *base or 0. */
int qos_devraw_lookup(const char *name, uint64_t len, uint64_t *base);

#endif
