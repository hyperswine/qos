#include "spi.h"
static int write_block(uint32_t lba, const uint32_t *p) {
#if defined(MPU_HANDOFF_INSTALL)
  if (!handoff_sector(lba)) return 0;
#elif defined(MPU_PAGE_INSTALL)
  if (!page_install_sector(lba)) return 0;
#elif defined(MPU_PAGE_DISK)
  if (!page_log_sector(lba)) return 0;
#elif defined(MPU_DESKTOP_INSTALL)
  /* Provisioning firmware only. Never accept a physical sector from
   * the UART. The installer can write one header and the first slot. */
  if (lba!=DESKTOP_HEADER && lba-DESKTOP_BLOCK>=DESKTOP_APP_BLOCKS) return 0;
#else
  if (lba - LOG_BLOCK >= LOG_BLOCKS) return 0;
#endif
  SPI_CTRL = CARD_RATE | 1u;
  int ok = 0;
  if (command(24, lba, 1) == 0) {
    spi(255);
    spi(254);
    for (int j = 0; j < 128; j++) {
      SPI_DATA4 = p[j];
      while (SPI_STATUS & 1) {
      }
    }
    spi(255);
    spi(255);
    uint32_t reply = 255;
    for (int j = 0; j < 32 && reply == 255; j++)
      reply = spi(255);
    for (int j = 0; j < 400000; j++)
      if (spi(255) == 255) {
        ok = (reply & 31) == 5;
        break;
      }
  }
  SPI_CTRL = CARD_RATE;
  spi(255);
  uint32_t b[128];
  if (!ok || !read_block(lba, b))
    return 0;
  for (int j = 0; j < 128; j++)
    if (b[j] != p[j])
      return 0;
  return 1;
}
