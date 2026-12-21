#pragma once
#include <stdint.h>
typedef struct {
  uint32_t blocks;
} sd_card_t;
void sd_use_dma(int enabled);
int sd_init(sd_card_t *card, uint32_t divider);
int sd_read(const sd_card_t *card, uint32_t block, uint8_t *dest);
int sd_write(const sd_card_t *card, uint32_t block, const uint8_t *src);
