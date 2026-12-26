/* One-off provisioning stage, never linked into a kernel: replace the app
 * pack in one card slot that is already written (the stock installer only
 * writes erased sectors). It refuses unless the slot's marker names the pack
 * it is told to replace (OLD_CRC). The marker is erased first, so a failed
 * run leaves a slot no kernel accepts; the pack follows, each sector read
 * back, then the rest of the slot is erased and the new marker comes last.
 * write.h lets this stage write the slot's own marker and sectors only. */
#include "card_size.h"
#include "game_volume.h"
#include "handoff_store.h"
#define MPU_HANDOFF_INSTALL 1
#include "write.h"
_Static_assert(HANDOFF_SLOT>=1 && HANDOFF_SLOT<=5,"slot 0 lies inside the first reservation");
_Static_assert(HANDOFF_SECTORS>HANDOFF_INDEX && HANDOFF_SECTORS<=HANDOFF_LIMIT,"bad pack length");
_Static_assert(GAME_BYTES==HANDOFF_LIMIT*512,"transfer size");
static void source(uint32_t i,uint32_t *dst) {
  volatile uint32_t *p=(volatile uint32_t *)(GAME_BASE+512*i);
  for (unsigned j=0;j<128;j++) dst[j]=p[j];
}
static int source_ok(void) {
  uint32_t data[128],crc=~0u;
  for (unsigned i=0;i<HANDOFF_SECTORS;i++) {
    source(i,data);
    for (unsigned j=0;j<128;j++) crc=crc_word(crc,data[j]);
  }
  return ~crc==DESKTOP_IMAGE_CRC;
}
static int install(void) {
  uint32_t data[128],check[128],blank[128];
  for (unsigned j=0;j<128;j++) blank[j]=~0u;
  if (!source_ok() || init_card()) return 0;
  unsigned last=last_sector();
  if (!handoff_mount(last,read_block,OLD_CRC)) { say("the slot does not hold the pack to replace\n"); return 0; }
  say("source verified, old pack found, erasing its marker\n");
  if (!write_block(HANDOFF_MARKER,blank) || !erased_sector(read_block,HANDOFF_MARKER)) return 0;
  for (unsigned i=0;i<HANDOFF_SECTORS;i++) {
    source(i,data);
    if (!write_block(HANDOFF_START+i,data) || !read_block(HANDOFF_START+i,check) || !desktop_match(data,check)) return 0;
  }
  say("pack written, erasing the rest of the slot\n");
  for (unsigned i=HANDOFF_SECTORS;i<HANDOFF_LIMIT;i++)
    if (!erased_sector(read_block,HANDOFF_START+i) && !write_block(HANDOFF_START+i,blank)) return 0;
  handoff_marker(data,HANDOFF_SECTORS,DESKTOP_IMAGE_CRC);
  return write_block(HANDOFF_MARKER,data) && handoff_mount(last,read_block,DESKTOP_IMAGE_CRC)==HANDOFF_SECTORS;
}
void rom_main(void) {
  UART_CTRL=4;
  say(install() ? "game install verified\n" : "game install refused or failed\n");
  say("installer end\n");
  for (;;) {}
}
