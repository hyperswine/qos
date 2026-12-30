/* Both app slots are read-only. Only the paging profile links the page writer. */
#include "sd.h"
#include "card_size.h"
#include "desktop_store.h"
#include "desktop_crc.h"
#ifndef DESKTOP_IMAGE_CRC
#error Require a pin for the installed app volume
#endif
#ifdef MPU_PAGE_DISK
#include "page_store.h"
#ifdef MPU_HANDOFF
#include "handoff_store.h"
static handoff_disk packed;
#endif
#include "write.h"
#define APP_START PAGE_APPS
#define MOUNT page_mounted
#define VIRTUAL_BLOCKS DESKTOP_BLOCKS
#else
#define APP_START DESKTOP_BLOCK
#define MOUNT desktop_mounted
#define VIRTUAL_BLOCKS DESKTOP_APP_BLOCKS
#endif
void sd_use_dma(int enabled) { (void)enabled; }
int sd_init(sd_card_t *card,uint32_t divider) {
  (void)divider;
  card->blocks=0;
  if (init_card()) return -1;
  unsigned start=APP_START,n=DESKTOP_APP_BLOCKS;
#ifdef MPU_HANDOFF
  packed.cached=packed.sectors=0;
  start=HANDOFF_START;
  n=handoff_mount(last_sector(),read_block,DESKTOP_IMAGE_CRC);
  if (!n) return -1;
#else
  if (!MOUNT(last_sector(),read_block,DESKTOP_IMAGE_CRC)) return -1;
#endif
  uint32_t data[128], crc=~0u;
  for (unsigned i=0;i<n;i++) {
    if (!read_block(start+i,data)) return -1;
#ifdef MPU_HANDOFF
    if (i<HANDOFF_INDEX) __builtin_memcpy(packed.index+128*i,data,512);
#endif
    for (int j=0;j<128;j++) crc=desktop_crc_word(crc,data[j]);
  }
  if (~crc!=DESKTOP_IMAGE_CRC) return -1;
#ifdef MPU_HANDOFF
  packed.sectors=n;
#endif
  card->blocks=VIRTUAL_BLOCKS;
  return 0;
}
static int read_unpacked(const sd_card_t *card,uint32_t index,uint8_t *dest) {
  uint32_t lba,data[128];
  if (index>=card->blocks) return -1;
#ifndef MPU_HANDOFF
  if (index<DESKTOP_APP_BLOCKS) lba=APP_START+index;
  else
#endif
  {
#ifdef MPU_PAGE_DISK
    if (index<PAGE_INDEX || !desktop_sector(index,&lba) || !page_log_sector(lba)) return -1;
#else
    return -1;
#endif
  }
  if (!read_block(lba,data)) return -1;
  __builtin_memcpy(dest,data,512);
  return 0;
}
int sd_read(const sd_card_t *card,uint32_t index,uint8_t *dest) {
#ifdef MPU_HANDOFF
  static uint8_t cache[4096];
  if (index>=card->blocks) return -1;
  if (index<HANDOFF_PAGES*8)
    return handoff_read(&packed,cache,read_block,index,dest) ? 0 : -1;
#endif
  return read_unpacked(card,index,dest);
}
int sd_write(const sd_card_t *card,uint32_t index,const uint8_t *src) {
#ifdef MPU_PAGE_DISK
  uint32_t lba,data[128];
  if (index>=card->blocks || !desktop_sector(index,&lba) || !page_log_sector(lba)) return -1;
  __builtin_memcpy(data,src,512);
  return write_block(lba,data) ? 0 : -1;
#else
  (void)card; (void)index; (void)src;
  return -1;
#endif
}

#ifdef MPU_HANDOFF
/* A BLOCK request already owns a full destination page. Keep journal
 * sectors on the ordinary mapped SD path. */
int sd_read_page(const sd_card_t *card, uint32_t sector, uint8_t *dest) {
  if ((sector & 7u) || sector >= card->blocks || card->blocks-sector < 8) return -1;
  if (sector < HANDOFF_PAGES*8)
    return handoff_page(&packed,read_block,sector/8,dest) ? 0 : -1;
  for (unsigned i=0; i<8; i++)
    if (read_unpacked(card,sector+i,dest+512*i)) return -1;
  return 0;
}
#endif
