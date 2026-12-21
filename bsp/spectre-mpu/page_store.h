#pragma once
#include "desktop_store.h"

/* A second read-only app slot, a reserved 3.25 MiB game extent, then
 * a separate 192-page QLog. An ordinary boot can only write that log. */
#define BASE_DESKTOP_CRC 0x3c1f2969u
#define PAGE_MARKER (DESKTOP_HEADER+1u)
#define PAGE_APPS (DESKTOP_BLOCK+DESKTOP_APP_BLOCKS)
#define PAGE_COUNT 192u
#define PAGE_SECTORS (PAGE_COUNT*8u)
#define PAGE_LOG (DESKTOP_END-PAGE_SECTORS)
#define PAGE_INDEX (PAGE_LOG-DESKTOP_BLOCK)
_Static_assert(PAGE_LOG-PAGE_APPS-DESKTOP_APP_BLOCKS==6656u,"desktop extents");
_Static_assert(PAGE_INDEX==14848u,"page device offset");

static inline int page_log_sector(uint32_t lba) {
  return lba-PAGE_LOG<PAGE_SECTORS;
}
static inline int page_install_sector(uint32_t lba) {
  return lba==PAGE_MARKER || lba-PAGE_APPS<DESKTOP_APP_BLOCKS || lba-PAGE_LOG<8u;
}
static void page_marker(uint32_t *out,uint32_t crc) {
  desktop_marker(out,crc);
  out[0]=0x32574451u;
  out[3]=PAGE_APPS;
  out[7]=PAGE_LOG;
  out[8]=PAGE_SECTORS;
}
static int page_mounted(unsigned last,card_read get,uint32_t crc) {
  uint32_t marker[128],data[128];
  page_marker(marker,crc);
  return desktop_mounted(last,get,BASE_DESKTOP_CRC) &&
      get(PAGE_MARKER,data) && desktop_match(data,marker);
}
static int erased_sector(card_read get,uint32_t lba) {
  uint32_t data[128];
  if (!get(lba,data)) return 0;
  for (unsigned i=0;i<128;i++) if (data[i]!=UINT32_MAX) return 0;
  return 1;
}
static inline int page_install(unsigned last,card_read get,card_write put,
                               card_source source,uint32_t crc) {
  uint32_t data[128],check[128];
  if (!desktop_mounted(last,get,BASE_DESKTOP_CRC)) return 0;
  for (unsigned i=PAGE_MARKER;i<DESKTOP_BLOCK;i++) if (!erased_sector(get,i)) return 0;
  for (unsigned i=PAGE_APPS;i<DESKTOP_END;i++) if (!erased_sector(get,i)) return 0;
  for (unsigned i=0;i<DESKTOP_APP_BLOCKS;i++) {
    source(i,data);
    if (!put(PAGE_APPS+i,data) || !get(PAGE_APPS+i,check) || !desktop_match(check,data)) return 0;
  }
  for (unsigned i=0;i<8;i++) {
    for (unsigned j=0;j<128;j++) data[j]=0;
    if (i==0) {
      const char *line="QLOG 1 v2 w0 c1 d168 s168 m0\n";
      for (unsigned j=0;line[j];j++) ((uint8_t *)data)[j]=line[j];
    }
    if (!put(PAGE_LOG+i,data) || !get(PAGE_LOG+i,check) || !desktop_match(check,data)) return 0;
  }
  page_marker(data,crc);
  return put(PAGE_MARKER,data) && page_mounted(last,get,crc);
}
