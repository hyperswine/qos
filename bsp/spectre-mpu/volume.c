/* Volatile qualification only. This backend has no SD MMIO and no SPI code.
 * Reuse the sector-to-page driver above it. A newly loaded volume lasts for
 * the session, including process exits and replacements. */
#include "mpu.h"
#include "sd.h"

#ifdef MPU_GAME
#include "game_volume.h"
#define BLOCKS (SAVE_BYTES/512)
#define START SAVE_BASE
#elif defined(MPU_DESKTOP)
#include "desktop_volume.h"
#define BLOCKS 4096u
static volatile uint8_t *sector(unsigned block) {
  return (volatile uint8_t *)desktop_address(512u * block);
}
#elif defined(MPU_DISPLAY_APP)
#define BLOCKS 2048u
#define START (MPU_SCAN_BASE - 2097152)
#elif defined(MPU_SOAK)
#define BLOCKS 4096u
#define START (MPU_SCAN_BASE - 1048576)
#else
#define BLOCKS 2048u
#define START MPU_SCAN_BASE
#endif
#ifndef MPU_DESKTOP
static volatile uint8_t *sector(unsigned block) {
  return (volatile uint8_t *)(uintptr_t)(START + 512u * block);
}
#endif
void sd_use_dma(int enabled) { (void)enabled; }
int sd_init(sd_card_t *card, uint32_t divider) {
  (void)divider;
  card->blocks = BLOCKS;
  return 0;
}
int sd_read(const sd_card_t *card, uint32_t block, uint8_t *dest) {
  if (block >= card->blocks)
    return -1;
  volatile uint8_t *bytes = sector(block);
  if (((uintptr_t)dest & 3u) == 0 && ((uintptr_t)bytes & 3u) == 0) {
    volatile uint32_t *src = (volatile uint32_t *)bytes;
    uint32_t *dst = (uint32_t *)dest;
    for (int i = 0; i < 128; i++)
      dst[i] = src[i];
  } else {
    for (int i = 0; i < 512; i++)
      dest[i] = bytes[i];
  }
  return 0;
}
int sd_write(const sd_card_t *card, uint32_t block, const uint8_t *src) {
  if (block >= card->blocks)
    return -1;
  volatile uint8_t *bytes = sector(block);
  if (((uintptr_t)src & 3u) == 0 && ((uintptr_t)bytes & 3u) == 0) {
    const uint32_t *s = (const uint32_t *)src;
    volatile uint32_t *dst = (volatile uint32_t *)bytes;
    for (int i = 0; i < 128; i++)
      dst[i] = s[i];
  } else {
    for (int i = 0; i < 512; i++)
      bytes[i] = src[i];
  }
  return 0;
}
