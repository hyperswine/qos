/* Explicit one-time installer for the surveyed QOS desktop range only.
 * Load via ram.py with --display and a known 2 MiB application image. */
#include "card_size.h"
#include "desktop_volume.h"
#include "desktop_store.h"
#ifdef MPU_PAGE_INSTALL
#include "page_store.h"
#else
#define MPU_DESKTOP_INSTALL 1
#endif
#include "write.h"
#ifndef DESKTOP_IMAGE_CRC
#error Set DESKTOP_IMAGE_CRC to the CRC32 of the approved complete image
#endif

static void source(uint32_t i,uint32_t *dst) {
  volatile uint32_t *p=(volatile uint32_t *)desktop_address(i*512u);
  for (int j=0;j<128;j++) dst[j]=p[j];
}
static int provision(void) {
  uint32_t data[128], crc=~0u;
  for (unsigned i=0;i<DESKTOP_APP_BLOCKS;i++) {
    source(i,data);
    if (!i && data[0]!=0x474f4c51u) return 0;
    for (int j=0;j<128;j++) crc=crc_word(crc,data[j]);
  }
  if (~crc!=DESKTOP_IMAGE_CRC || init_card()) return 0;
  say("desktop source verified, checking erased range\n");
#ifdef MPU_PAGE_INSTALL
  uint32_t old=~0u;
  unsigned last=last_sector();
  if (!desktop_mounted(last,read_block,BASE_DESKTOP_CRC)) return 0;
  for (unsigned i=0;i<DESKTOP_APP_BLOCKS;i++) {
    if (!read_block(DESKTOP_BLOCK+i,data)) return 0;
    for (unsigned j=0;j<128;j++) old=crc_word(old,data[j]);
  }
  if (~old!=BASE_DESKTOP_CRC) return 0;
  return page_install(last,read_block,write_block,source,~crc);
#else
  return desktop_install(last_sector(),read_block,write_block,source,~crc);
#endif
}
void rom_main(void) {
  UART_CTRL=4;
  say(provision() ? "desktop install verified\n" : "desktop install refused or failed\n");
  say("installer end\n");
  for (;;) {}
}
