#include "spi.h"
static int boot(void) {
  uint32_t header[128];
  int e = init_card();
  if (e)
    return e;
  if (!read_block(SLOT_BLOCK, header))
    return 6;
  if (header[0] != MAGIC_SLOT || header[1] == 0u || header[1] > MAX_BYTES ||
      (header[1] & 3u))
    return 7;
  uint32_t words = header[1] / 4u, crc = ~0u;
  for (uint32_t at = 0; at < words; at += 128u)
    if (!read_block(SLOT_BLOCK + 1u + at / 128u, SDRAM + at))
      return 8;
  for (uint32_t i = 0; i < words; i++)
    crc = crc_word(crc, SDRAM[i]);
  if (~crc != header[2])
    return 9;
  say("MPU SD OK ");
  hex(header[1]);
  put(' ');
  hex(~crc);
  put(10);
  UART_CTRL = 4;
  asm volatile("fence.i; jr %0" ::"r"(SDRAM) : "memory");
  __builtin_unreachable();
}
void rom_main(void) {
  asm volatile("csrw mie,zero; csrw mstatus,zero");
  for (;;) {
    say("MPU SD boot\n");
    int e = boot();
    say("MPU SD error ");
    hex(e);
    put(10);
    while (!(UART_STATUS & 2) || UART_RX != 'S') {
    }
  }
}
