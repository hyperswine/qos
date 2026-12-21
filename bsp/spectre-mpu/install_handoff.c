/* Provisioning only, never linked into the kernel. The host pads the
 * G payload with zeros and places the packed disk at GAME_BASE. */
#include "card_size.h"
#include "game_volume.h"
#include "handoff_store.h"
#define MPU_HANDOFF_INSTALL 1
#include "write.h"
_Static_assert(HANDOFF_SECTORS>HANDOFF_INDEX && HANDOFF_SECTORS<=HANDOFF_LIMIT,"bad pack length");
_Static_assert(GAME_BYTES==HANDOFF_LIMIT*512,"transfer size");
static void source(uint32_t i,uint32_t *dst) {
  volatile uint32_t *p=(volatile uint32_t *)(GAME_BASE+512*i);
  for (unsigned j=0;j<128;j++) dst[j]=p[j];
}
static int verified(uint32_t start,unsigned sectors,uint32_t expected) {
  uint32_t data[128],crc=~0u;
  for (unsigned i=0;i<sectors;i++) {
    if (!start) source(i,data);
    else if (!read_block(start+i,data)) return 0;
    for (unsigned j=0;j<128;j++) crc=crc_word(crc,data[j]);
  }
  return ~crc==expected;
}
static int install(void) {
  if (!verified(0,HANDOFF_SECTORS,DESKTOP_IMAGE_CRC) || init_card()) return 0;
  unsigned last=last_sector();
  if (!page_mounted(last,read_block,PAGED_CRC) ||
      !verified(DESKTOP_BLOCK,DESKTOP_APP_BLOCKS,BASE_DESKTOP_CRC) ||
      !verified(PAGE_APPS,DESKTOP_APP_BLOCKS,PAGED_CRC)) return 0;
  say("source and A/B verified, checking erased game sectors\n");
  return handoff_install(last,read_block,write_block,source,HANDOFF_SECTORS,DESKTOP_IMAGE_CRC);
}
void rom_main(void) {
  UART_CTRL=4;
  say(install() ? "game install verified\n" : "game install refused or failed\n");
  say("installer end\n");
  for (;;) {}
}
