#pragma once
#include "desktop_card.h"

/* Sector zero of the ownership header commits the first 2 MiB app
 * slot. The other seven header sectors stay erased for future slots.
 * The installed QLog has no writer. Normal boots cannot provision. */
#define DESKTOP_APP_BLOCKS 4096u
#define DESKTOP_MAGIC 0x31574451u
_Static_assert(DESKTOP_APP_BLOCKS<=DESKTOP_BLOCKS,"desktop slot outside volume");

typedef int (*card_read)(uint32_t,volatile uint32_t *);
typedef int (*card_write)(uint32_t,const uint32_t *);
typedef void (*card_source)(uint32_t,uint32_t *);

static void desktop_marker(uint32_t *data, uint32_t crc) {
  for (unsigned i=0;i<128;i++) data[i]=0;
  data[0]=DESKTOP_MAGIC;
  data[1]=DESKTOP_HEADER;
  data[2]=DESKTOP_END;
  data[3]=DESKTOP_BLOCK;
  data[4]=DESKTOP_APP_BLOCKS;
  data[5]=crc;
  data[6]=~crc;
}

static int desktop_match(const uint32_t *a,const uint32_t *b) {
  for (unsigned i=0;i<128;i++) if (a[i]!=b[i]) return 0;
  return 1;
}

static int desktop_mounted(unsigned last,card_read get,uint32_t crc) {
  uint32_t data[128], marker[128];
  desktop_marker(marker,crc);
  return last==DESKTOP_LAST && get(0,data) && desktop_layout((const uint8_t *)data,last)
    && get(DESKTOP_HEADER,data) && desktop_match(data,marker);
}

/* The source has already passed the UART CRC and the independent build
 * pin. Verify every written sector before publishing the marker. A partial
 * install has no valid marker and also fails a second blank preflight. */
static inline int desktop_install(unsigned last,card_read get,card_write put,
                                   card_source source,uint32_t crc) {
  uint32_t data[128], check[128];
  if (!desktop_erased(last,get)) return 0;
  for (unsigned i=0;i<DESKTOP_APP_BLOCKS;i++) {
    uint32_t lba;
    if (!desktop_sector(i,&lba)) return 0;
    source(i,data);
    if (!put(lba,data) || !get(lba,check) || !desktop_match(check,data)) return 0;
  }
  desktop_marker(data,crc);
  return put(DESKTOP_HEADER,data) && desktop_mounted(last,get,crc);
}
