/* sd_spi.h -- BLOCK class driver over Simple-Risc's SPI SD port (Spectre).
 *
 * Intent:
 *   Expose a contiguous window of an SD card (`pages` 4 KiB pages starting
 *   at 512-byte sector `lba0`, 8 sectors per page) as a qos_block_ops
 *   instance backed by Simple-Risc's boards/tangnano20k/c/sd.c. Boards
 *   declare an `sd_spi_t`, call `sd_spi_setup` in their device setup hook,
 *   and register `&sd_spi_ops` with `.cls = FPR_DEV_BLOCK`.
 *   Implementation lives in hal/drivers/sd_spi.c.
 */
#ifndef QOS_SD_SPI_H
#define QOS_SD_SPI_H
#include "sd.h"
#include "../classes/block.h"

typedef struct {
  uint32_t lba0;      /* first sector of the volume */
  uint32_t pages;     /* pages in the volume */
  uint8_t format;     /* zero the whole window at setup */
  uint8_t read_only;  /* refuse writes */
  uint8_t ready;
  sd_card_t card;
} sd_spi_t;

extern const qos_block_ops sd_spi_ops;
void sd_spi_setup(sd_spi_t *s);
#endif
