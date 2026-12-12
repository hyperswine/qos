/* Intent: Unified host-side diagnostic log plane (hal/unix/hostlog.c) and
 * bounded-wait stdout console emitter shared across QOS Portable and POSIX.
 * Invariant: qos_hostlog mirrors to stderr and replays pre-registration lines
 * to the app's /logs/host sink once registered; never call qos_hostlog from
 * allocation sites, fault handlers, or under app console/log locks
 * (qos_console_putc logs stall notices to stderr only to avoid deadlock). */
#ifndef QOS_HOSTLOG_H
#define QOS_HOSTLOG_H

#include <stdint.h>

void qos_hostlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void qos_hostlog_set_sink(void (*sink)(const char *line, uint64_t n));
void qos_console_putc(char c);

#endif /* QOS_HOSTLOG_H */
