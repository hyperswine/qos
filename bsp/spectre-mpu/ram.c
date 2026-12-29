/* Development UART stage. Receive System into SDRAM only. No SD commands.
 * Echo one acknowledgement per 4 KiB and check the entire image before entry.
 */
#include "spi.h"
#include "desktop_volume.h"
#include "game_volume.h"
#define DIVIDER REG(MPU_UART + 16)
#ifdef SPU_SERVER
/* The Spectre-SPU's server kernels carry a whole application and its
 * libraries. Nothing but SDRAM bounds an image loaded over the UART; the
 * 2 MiB of board.h is the SD boot slot's size. 4 MiB leaves the other half
 * of memory for the heap. */
#undef MAX_BYTES
#define MAX_BYTES 0x400000u
#endif
static unsigned get(void) {
  while (!(UART_STATUS & 2)) {
  }
  return UART_RX & 255;
}
static unsigned word(void) {
  unsigned v = get();
  v |= get() << 8;
  v |= get() << 16;
  return v | (get() << 24);
}
static void rate(unsigned divider) {
  while (!(UART_STATUS & 1)) {
  }
  DIVIDER = divider;
}
static volatile uint32_t *disk_word(unsigned request, unsigned index) {
  unsigned offset = index * 4;
  if (request == 'G') return (volatile uint32_t *)game_address(offset);
  if (request == 'M') return (volatile uint32_t *)desktop_address(offset);
  uintptr_t base = request == 'D' ? MPU_SCAN_BASE - 2097152u :
                   request == 'W' ? MPU_SCAN_BASE - 1048576u : MPU_SCAN_BASE;
  return (volatile uint32_t *)(base + offset);
}
void rom_main(void) {
  asm volatile("csrw mie,zero; csrw mstatus,zero");
  UART_CTRL = 4;
  UART_STATUS = 4;
  say("MPU RAM\n");
  rate(CORE_MHZ * 4u / 3u); /* 750000 baud */
  unsigned request = get();
  if (request != '?' && request != 'V' && request != 'W' && request != 'D' && request != 'M' && request != 'G')
    for (;;) {
    }
  put('!');
  unsigned n = word(), want = word();
  unsigned volume = request != '?' ? word() : 0;
  unsigned capacity = request == 'G' ? GAME_TRANSFER : (request == 'W' || request == 'M') ? 2097152u : 1048576u;
  if (!n || n > MAX_BYTES || (n & 3) || volume > capacity || (volume & 3))
    for (;;) {
    }
  for (unsigned i = 0; i < (n + volume) / 4; i++) {
    unsigned v = word();
    if (i < n / 4)
      SDRAM[i] = v;
    else
      *disk_word(request, i - n / 4) = v;
    if ((i & 1023) == 1023 || i + 1 == (n + volume) / 4)
      put(UART_STATUS & 4 ? '-' : '+');
  }
  rate((CORE_MHZ * 1000000u + 57600u) / 115200u);
  if (volume)
    for (unsigned i = volume / 4; i < capacity / 4; i++)
      *disk_word(request, i) = 0;
  unsigned crc = ~0u;
  for (unsigned i = 0; i < n / 4; i++)
    crc = crc_word(crc, SDRAM[i]);
  for (unsigned i = 0; i < volume / 4; i++)
    crc = crc_word(crc, *disk_word(request, i));
  if (~crc != want || (UART_STATUS & 4)) {
    say("ERR RAM\n");
    for (;;) {
    }
  }
  say("MPU RAM OK ");
  hex(~crc);
  put(10);
  asm volatile("fence.i; jr %0" ::"r"(SDRAM) : "memory");
  __builtin_unreachable();
}
