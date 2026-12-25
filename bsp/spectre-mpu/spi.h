#pragma once
#include "board.h"
/* SPI divides the system clock by 2 * (divider + 1). Keep the
 * card at 6 MHz on the 72 MHz image and 6.75 MHz at 54 and 81 MHz. */
#if defined(CORE_MHZ) && (CORE_MHZ == 72 || CORE_MHZ == 81)
#define CARD_RATE (5u << 8)
#else
#define CARD_RATE (3u << 8)
#endif
static void put(char c) {
  while (!(UART_STATUS & 1u)) {
  }
  UART_TX = (uint8_t)c;
}
static void say(const char *s) {
  while (*s)
    put(*s++);
}
static void hex(uint32_t v) {
  for (int i = 28; i >= 0; i -= 4)
    put("0123456789abcdef"[(v >> i) & 15u]);
}

static uint32_t crc_word(uint32_t crc, uint32_t w) {
  static const uint32_t table[16] = {
      0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4,
      0x4db26158, 0x5005713c, 0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
      0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
  crc ^= w;
  for (int i = 0; i < 8; i++)
    crc = (crc >> 4) ^ table[crc & 15u];
  return crc;
}
static uint32_t spi(uint32_t b) {
  SPI_DATA = b;
  while (SPI_STATUS & 1u) {
  }
  return SPI_DATA;
}
static uint32_t command(uint32_t n, uint32_t arg, uint32_t crc) {
  spi(255);
  spi(64u + n);
  for (int i = 24; i >= 0; i -= 8)
    spi((arg >> i) & 255u);
  spi(crc);
  for (int i = 0; i < 16; i++) {
    uint32_t r = spi(255);
    if (r < 128u)
      return r;
  }
  return 255;
}
static int read_block(uint32_t block, volatile uint32_t *to) {
  SPI_CTRL = CARD_RATE | 1u;
  uint32_t token = 255;
  if (command(17, block, 1) == 0)
    for (uint32_t i = 0; i < 200000u && token == 255u; i++)
      token = spi(255);
  if (token == 254u) {
    for (int i = 0; i < 128; i++) {
      SPI_DATA4 = ~0u;
      while (SPI_STATUS & 1u) {
      }
      to[i] = SPI_DATA4;
    }
    spi(255);
    spi(255);
  }
  SPI_CTRL = CARD_RATE;
  spi(255);
  return token == 254u;
}
static int init_card(void) {
  uint32_t r = 255, v = 0, tries;
  SPI_CTRL =
      255u << 8; /* 105 or 141 kHz, at least 74 clocks before the card is selected */
  for (int i = 0; i < 10; i++)
    spi(255);
  SPI_CTRL = (255u << 8) | 1u;
  for (int i = 0; i < 10 && r != 1u; i++)
    r = command(0, 0, 0x95);
  if (r != 1u)
    return 1; /* no card */
  if (command(8, 0x1aa, 0x87) != 1u)
    return 2;
  for (int i = 0; i < 4; i++)
    v = v << 8 | spi(255);
  if ((v & 0xfffu) != 0x1aau)
    return 2;
  for (tries = 0; tries < 2000u; tries++) {
    if (command(55, 0, 1) > 1u)
      return 3;
    r = command(41, 1u << 30, 1);
    if (r == 0u)
      break;
    if (r != 1u)
      return 3;
  }
  if (r != 0u || command(58, 0, 1) != 0u)
    return 4;
  for (int i = 0; i < 4; i++)
    v = v << 8 | spi(255);
  if (!(v & (1u << 30)))
    return 5; /* only block-addressed cards */
  return 0;
}
