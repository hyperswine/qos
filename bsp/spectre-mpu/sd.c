/* One QLog window only. Keep the bounds check here as well as in sd_spi. */
#include "sd.h"
#include "write.h"

void sd_use_dma(int enabled) { (void)enabled; }
int sd_init(sd_card_t *card, uint32_t divider) {
  (void)divider;
  int result = init_card();
  card->blocks = result ? 0 : LOG_BLOCK + LOG_BLOCKS;
  return result;
}

int sd_read(const sd_card_t *card, uint32_t block, uint8_t *dest) {
  uint32_t words[128];
  if (block - LOG_BLOCK >= LOG_BLOCKS || block >= card->blocks ||
      !read_block(block, words))
    return -1;
  for (int i = 0; i < 512; i++)
    dest[i] = ((uint8_t *)words)[i];
  return 0;
}

int sd_write(const sd_card_t *card, uint32_t block, const uint8_t *src) {
  uint32_t words[128];
  if (block - LOG_BLOCK >= LOG_BLOCKS || block >= card->blocks)
    return -1;
  for (int i = 0; i < 512; i++)
    ((uint8_t *)words)[i] = src[i];
  return write_block(block, words) ? 0 : -1;
}
