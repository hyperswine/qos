/* uart16550.h -- 16550-compatible UART as a CONSOLE class instance.
 *
 * Intent:
 *   Define the `uart16550_t` state and `uart16550_ops` table for both QEMU
 *   virt's MMIO UART0 (`rd`/`wr` NULL for direct MMIO at `base`) and QOS
 *   Portable's emulated UART (custom `rd`/`wr` callbacks routed through its
 *   HAL table). Implementation lives in hal/drivers/uart16550.c.
 */

/* uart16550.h -- a 16550-compatible UART as a CONSOLE instance (console.h).
 * QEMU virt's UART0, and QOS Portable's emulated one through its MMIO table. */
#ifndef QOS_DRIVER_UART16550_H
#define QOS_DRIVER_UART16550_H
#include <stdint.h>
#include "../classes/console.h"

typedef struct uart16550 {
  uintptr_t base;
  /* register access; both NULL means plain MMIO at base (QEMU virt).
   * QOS Portable routes them through its HAL table. */
  uint8_t (*rd)(uintptr_t addr);
  void (*wr)(uintptr_t addr, uint8_t v);
} uart16550_t;

extern const qos_console_ops uart16550_ops;

#endif
