/* Intent: CONSOLE device-class vtable contract (qos_console_ops) shared by
 * hal/classes/console.c, UART.qa, and all console drivers (16550, qlink, tty).
 * Invariant: ops never block for the medium; bytes counted by write are never
 * dropped; RX overflow drops newest bytes without blocking; irq is level-
 * triggered and cleared by arm(st, 0, 0). */
#ifndef QOS_CLASS_CONSOLE_H
#define QOS_CLASS_CONSOLE_H
#include <stdint.h>

#define QOS_CONSOLE_OPS_VERSION 1u

typedef struct qos_console_ops {
  uint32_t version; /* QOS_CONSOLE_OPS_VERSION */
  void (*open)(void *st);
  uint32_t (*write)(void *st, const uint8_t *p, uint32_t n);
  uint32_t (*read)(void *st, uint8_t *dst, uint32_t max);
  void (*arm)(void *st, int rx, int tx);
  uint32_t (*size)(void *st); /* cols << 16 | rows, 0 unknown; may be NULL */
} qos_console_ops;

#endif
