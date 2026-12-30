/* loader.c -- the RAM-loaded first stage of a QOS kernel on the ESP32-P4.
 *
 * Intent: the ROM downloader can put 64 KiB in internal RAM; a kernel is
 * megabytes and lives in the PSRAM, which the ROM does not bring up. This
 * image does: it moves the CPU to its fast clock (clock.c), starts the
 * PSRAM (psram.c), takes the kernel over the console UART, checks it, and
 * jumps to it with the memory's size in a0.
 *
 * Wire, after the line "P4 LOADER ready" at 115,200 baud:
 *   host: "QLD1", length (4 bytes, low first), CRC-32 of the image (same)
 *   board: "P4 LOADER taking N bytes" then it listens at LOAD_BAUD
 *   host: at LOAD_BAUD, "QGO!" and then the image, no framing (the board
 *         does nothing else meanwhile, so nothing paces it). The mark is
 *         there because either end changing speed can put a stray byte on
 *         the line.
 *   host: back at 115,200 once its last byte has left, the one byte 'G'
 *   board: back at 115,200, it waits for that byte (so nothing it says
 *         meets a host still at the other speed), then "P4 LOADER jump" or
 *         a line saying what failed
 * A gap of 3 s in the image ends the wait: the count taken so far is
 * reported. Nothing is written to flash.
 */
#include "p4.h"
#include "psram.h"

#ifndef LOAD_BAUD
#define LOAD_BAUD 921600u
#endif

static uint32_t crc32(const uint8_t *p, uint32_t n) {
  static const uint32_t nibble[16] = {0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
                                      0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
  uint32_t c = 0xffffffffu;
  while (n--) {
    c ^= *p++;
    c = nibble[c & 15] ^ (c >> 4);
    c = nibble[c & 15] ^ (c >> 4);
  }
  return ~c;
}

static int byte_within(uint32_t us) {
  uint64_t end = p4_now_us() + us;
  for (;;) {
    int b = p4_getc();
    if (b >= 0) return b;
    if (p4_now_us() > end) return -1;
  }
}

void p4_main(void) {
  p4_clock_init();
  p4_delay_us(1500000); /* a host that has just loaded this is not listening yet */
  if (!p4_revision_known()) { p4_puts("P4 LOADER FAIL: unknown chip revision\n"); return; }
  if (!p4_cpu_fast()) p4_puts("P4 LOADER: the CPU PLL did not calibrate; staying on the 40 MHz crystal\n");
  uint32_t bytes = psram_start();
  if (!bytes) { p4_puts("P4 LOADER FAIL: no PSRAM\n"); return; }
  while (p4_getc() >= 0) {}
  p4_puts("P4 LOADER ready\n");
  /* the header, found in whatever else arrives */
  static const char magic[4] = "QLD1";
  uint32_t matched = 0;
  while (matched < 4) {
    int b = byte_within(1000000);
    if (b < 0) continue;
    matched = b == magic[matched] ? matched + 1 : b == magic[0] ? 1 : 0;
  }
  uint32_t word[2] = {0, 0};
  for (int i = 0; i < 8; i++) {
    int b = byte_within(1000000);
    if (b < 0) { p4_puts("P4 LOADER FAIL: the header stopped short\n"); return; }
    word[i / 4] |= (uint32_t)b << (8 * (i % 4));
  }
  uint32_t length = word[0], want = word[1];
  if (!length || length > bytes) {
    p4_puts("P4 LOADER FAIL: an image of "); p4_dec(length); p4_puts(" bytes, memory of "); p4_dec(bytes); p4_puts("\n");
    return;
  }
  p4_puts("P4 LOADER taking "); p4_dec(length); p4_puts(" bytes\n");
  p4_console_drain();
  p4_console_baud(LOAD_BAUD);
  (void)p4_console_overran();
  uint8_t *image = (uint8_t *)PSRAM_BASE;
  uint32_t got = 0;
  static const char go[4] = "QGO!";
  for (matched = 0; matched < 4;) {
    int b = byte_within(3000000);
    if (b < 0) break;
    matched = b == go[matched] ? matched + 1 : b == go[0] ? 1 : 0;
  }
  uint64_t quiet_at = p4_now_us() + 3000000;
  while (matched == 4 && got < length) {
    uint32_t n = p4_read(image + got, length - got);
    if (n) { got += n; quiet_at = p4_now_us() + 3000000; }
    else if (p4_now_us() > quiet_at) break;
  }
  int overran = p4_console_overran();
  p4_console_baud(115200);
  if (got == length) {
    int b;
    do b = byte_within(5000000); while (b >= 0 && b != 'G');
    if (b < 0) { p4_puts("P4 LOADER FAIL: the image came whole, but the host never said it was back at 115200\n"); return; }
  }
  if (got < length || overran) {
    p4_puts("P4 LOADER FAIL: took "); p4_dec(got); p4_puts(" of "); p4_dec(length);
    p4_puts(overran ? " bytes; the UART dropped bytes\n" : matched < 4 ? " bytes: the start mark did not come\n" : " bytes, then nothing for 3 s\n");
    return;
  }
  uint32_t have = crc32(image, length);
  if (have != want) {
    /* which part went wrong: the CRC of each 64 KiB, for the host to compare */
    for (uint32_t at = 0; at < length; at += 65536) {
      p4_puts("P4 LOADER block "); p4_dec(at / 65536); p4_putc(' ');
      p4_hex(crc32(image + at, length - at < 65536 ? length - at : 65536)); p4_puts("\n");
    }
    p4_puts("P4 LOADER FAIL: CRC "); p4_hex(have); p4_puts(", the host said "); p4_hex(want); p4_puts("\n");
    return;
  }
  psram_code_written();
  p4_puts("P4 LOADER jump\n");
  p4_console_drain();
  ((void (*)(uint32_t, uintptr_t))PSRAM_BASE)(bytes, 0);
}
