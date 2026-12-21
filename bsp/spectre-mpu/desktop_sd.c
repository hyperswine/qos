/* Both app slots are read-only. Only the paging profile links the page writer. */
#include "sd.h"
#include "card_size.h"
#include "desktop_store.h"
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
    for (int j=0;j<128;j++) crc=crc_word(crc,data[j]);
  }
  if (~crc!=DESKTOP_IMAGE_CRC) return -1;
#ifdef MPU_HANDOFF
  packed.sectors=n;
#endif
  card->blocks=VIRTUAL_BLOCKS;
  return 0;
}
int sd_read(const sd_card_t *card,uint32_t index,uint8_t *dest) {
  uint32_t lba,data[128];
  if (index>=card->blocks) return -1;
#ifdef MPU_HANDOFF
  if (index<HANDOFF_PAGES*8) return handoff_read(&packed,read_block,index,dest) ? 0 : -1;
#else
  if (index<DESKTOP_APP_BLOCKS) lba=APP_START+index;
#endif
#ifdef MPU_PAGE_DISK
  else if (index>=PAGE_INDEX && desktop_sector(index,&lba) && page_log_sector(lba)) {}
#endif
  else return -1;
  if (!read_block(lba,data)) return -1;
  for (int i=0;i<512;i++) dest[i]=((uint8_t *)data)[i];
  return 0;
}
int sd_write(const sd_card_t *card,uint32_t index,const uint8_t *src) {
#ifdef MPU_PAGE_DISK
  uint32_t lba,data[128];
  if (index>=card->blocks || !desktop_sector(index,&lba) || !page_log_sector(lba)) return -1;
  for (int i=0;i<512;i++) ((uint8_t *)data)[i]=src[i];
  return write_block(lba,data) ? 0 : -1;
#else
  (void)card; (void)index; (void)src;
  return -1;
#endif
}
