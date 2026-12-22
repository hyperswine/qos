/* Pack a fresh mkdisk QLog for the read-only Spectre game extent. Host tool:
 *
 *   cc -std=c11 -O2 $(pkg-config --cflags --libs liblz4) tools/pack-handoff.c -o pack-handoff
 *   ./pack-handoff SOURCE.img OUTPUT.pack
 *
 * The output starts with one index entry a page: its first sector in the low
 * half and its stored bytes in the high half. Every page is a raw LZ4 block
 * of its own, or plain when LZ4 does not shrink it, padded to a sector.
 * Prints the sector count and CRC32 that the installer and kernel pin. */
#include <lz4.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PAGE = 4096, PAGES = 1536, SECTOR = 512, SECTORS = 6656 };

static void fail(const char *why) {
  fprintf(stderr, "pack-handoff: %s\n", why);
  exit(1);
}
static uint32_t crc32(const uint8_t *p, size_t n) {
  uint32_t c = ~0u;
  while (n--) {
    c ^= *p++;
    for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0);
  }
  return ~c;
}
static void put16(uint8_t *p, unsigned v) { p[0] = v; p[1] = v >> 8; }

int main(int argc, char **argv) {
  if (argc != 3) fail("usage: pack-handoff SOURCE.img OUTPUT.pack");
  FILE *in = fopen(argv[1], "rb");
  if (!in) fail("cannot open the source");
  static uint8_t data[PAGES * PAGE], out[SECTORS * SECTOR];
  size_t size = fread(data, 1, sizeof data, in);
  if (ferror(in) || size < PAGE) fail("cannot read the source");

  /* The header names the head page and the volume's end, written twice. */
  unsigned head, d, s;
  char want[PAGE] = {0};
  if (sscanf((char *)data, "QLOG %u v2 w0 c1 d%u s%u m0", &head, &d, &s) != 3 || d != s)
    fail("expected a fresh, unpacked QLog");
  snprintf(want, sizeof want, "QLOG %u v2 w0 c1 d%u s%u m0\n", head, d, s);
  if (memcmp(data, want, strlen(want) + 1)) fail("expected a fresh, unpacked QLog");
  if (head <= 1 || head >= PAGES - 256) fail("no room for metadata");
  if (size < (size_t)head * PAGE) fail("truncated QLog");
  for (size_t i = (size_t)head * PAGE; i < size; i++)
    if (data[i]) fail("non-empty QLog tail");
  for (int c; (c = getc(in)) != EOF;)
    if (c) fail("non-empty QLog tail");
  fclose(in);

  memset(data, 0, PAGE);
  snprintf((char *)data, PAGE, "QLOG %u v2 w0 c1 d1280 s1280 m0\n", head);
  size_t used = PAGES * 4;
  for (unsigned i = 0; i < head; i++) {
    const uint8_t *page = data + (size_t)i * PAGE;
    char buf[LZ4_COMPRESSBOUND(PAGE)];
    int n = LZ4_compress_default((const char *)page, buf, PAGE, sizeof buf);
    if (n < 1) fail("LZ4 failed");
    const void *block = n < PAGE ? (const void *)buf : page;
    if (n > PAGE) n = PAGE;
    size_t next = (used + n + SECTOR - 1) / SECTOR * SECTOR;
    if (next > sizeof out) fail("image exceeds game extent");
    put16(out + 4 * i, used / SECTOR);
    put16(out + 4 * i + 2, n);
    memcpy(out + used, block, n);
    used = next;
  }
  FILE *to = fopen(argv[2], "wbx"); /* never over an existing pack */
  if (!to) fail("cannot create the output; it must not exist");
  if (fwrite(out, 1, used, to) != used || fclose(to)) fail("cannot write the output");
  printf("%u pages, %zu sectors, CRC32=%08x\n", head, used / SECTOR, crc32(out, used));
}
