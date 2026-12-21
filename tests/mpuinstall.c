/* Memory-only backend. Treat every out-of-range operation as a failure. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../bsp/spectre-mpu/handoff_store.h"

/* Build with -DHANDOFF_SLOT=1 to check a slot behind the reservation. */
#define CARD_END (HANDOFF_SLOT ? HANDOFF_START+HANDOFF_LIMIT : DESKTOP_END)
static uint32_t sectors[CARD_END-DESKTOP_HEADER][128],mbr[128];
static unsigned writes,fail_at,corrupt_at;
static int get(uint32_t lba,volatile uint32_t *out) {
  assert(lba==0 || (lba>=DESKTOP_HEADER && lba<CARD_END));
  uint32_t *src=lba ? sectors[lba-DESKTOP_HEADER] : mbr;
  for (unsigned i=0;i<128;i++) out[i]=src[i];
  if (writes && lba==corrupt_at) out[9]^=1;
  return 1;
}
static int put(uint32_t lba,const uint32_t *data) {
  assert(writes<=DESKTOP_APP_BLOCKS);
  assert(lba==(writes==DESKTOP_APP_BLOCKS ? DESKTOP_HEADER : DESKTOP_BLOCK+writes));
  if (lba==fail_at) return 0;
  memcpy(sectors[lba-DESKTOP_HEADER],data,512);
  writes++;
  return 1;
}
static int put_page(uint32_t lba,const uint32_t *data) {
  assert(page_install_sector(lba));
  assert(writes<=4104);
  assert(lba==(writes<4096 ? PAGE_APPS+writes : writes<4104 ? PAGE_LOG+writes-4096 : PAGE_MARKER));
  if (lba==fail_at) return 0;
  memcpy(sectors[lba-DESKTOP_HEADER],data,512);
  writes++;
  return 1;
}
static int put_game(uint32_t lba,const uint32_t *data) {
  assert(handoff_sector(lba));
  assert(lba==(writes==HANDOFF_LIMIT ? HANDOFF_MARKER : HANDOFF_START+writes));
  if (lba==fail_at) return 0;
  memcpy(sectors[lba-DESKTOP_HEADER],data,512);
  writes++;
  return 1;
}
static void source(uint32_t i,uint32_t *data) {
  for (unsigned j=0;j<128;j++) data[j]=i*128+j;
}
static void reset(void) {
  writes=0; fail_at=corrupt_at=UINT32_MAX;
  memset(sectors,255,sizeof sectors);
}
static int install(void) { return desktop_install(DESKTOP_LAST,get,put,source,456); }
int main(void) {
  uint8_t *p=(uint8_t *)mbr;
  p[450]=0x83; p[455]=32; p[459]=224; p[460]=52; p[461]=7;
  p[466]=6; p[472]=53; p[473]=7; p[475]=128; p[510]=85; p[511]=170;
  reset();
  assert(!desktop_mounted(DESKTOP_LAST,get,456));
  assert(!desktop_install(DESKTOP_LAST-1,get,put,source,456) && writes==0);
  sectors[DESKTOP_END-DESKTOP_HEADER-1][127]=0;
  assert(!install() && writes==0);
  reset(); fail_at=DESKTOP_BLOCK+37;
  assert(!install() && writes==37 && !desktop_mounted(DESKTOP_LAST,get,456));
  fail_at=UINT32_MAX;
  assert(!install() && writes==37);
  reset(); corrupt_at=DESKTOP_BLOCK+1;
  assert(!install() && writes==2 && !desktop_mounted(DESKTOP_LAST,get,456));
  reset(); fail_at=DESKTOP_HEADER;
  assert(!install() && writes==4096 && !desktop_mounted(DESKTOP_LAST,get,456));
  reset();
  assert(install() && writes==4097);
  assert(!install() && writes==4097);
  assert(desktop_mounted(DESKTOP_LAST,get,456));
  assert(!desktop_mounted(DESKTOP_LAST,get,457));
  sectors[0][127]=1;
  assert(!desktop_mounted(DESKTOP_LAST,get,456));
  for (unsigned i=1;i<DESKTOP_END-DESKTOP_HEADER;i++)
    for (unsigned j=0;j<128;j++)
      assert(sectors[i][j]==(i>=8 && i<4104 ? (i-8)*128+j : UINT32_MAX));
  assert(!page_install(DESKTOP_LAST,get,put_page,source,789));
  reset();
  assert(desktop_install(DESKTOP_LAST,get,put,source,BASE_DESKTOP_CRC));
  writes=0;
  sectors[DESKTOP_END-DESKTOP_HEADER-1][127]=0;
  assert(!page_install(DESKTOP_LAST,get,put_page,source,789) && writes==0);
  sectors[DESKTOP_END-DESKTOP_HEADER-1][127]=UINT32_MAX;
  corrupt_at=PAGE_APPS+9;
  assert(!page_install(DESKTOP_LAST,get,put_page,source,789) && writes==10);
  assert(!page_mounted(DESKTOP_LAST,get,789));
  reset();
  assert(desktop_install(DESKTOP_LAST,get,put,source,BASE_DESKTOP_CRC));
  writes=0;
  assert(page_install(DESKTOP_LAST,get,put_page,source,789) && writes==4105);
  assert(!page_install(DESKTOP_LAST,get,put_page,source,789) && writes==4105);
  assert(page_mounted(DESKTOP_LAST,get,789));
  assert(!page_mounted(DESKTOP_LAST,get,123));
  assert(desktop_mounted(DESKTOP_LAST,get,BASE_DESKTOP_CRC));
  for (unsigned i=0;i<DESKTOP_APP_BLOCKS;i++)
    for (unsigned j=0;j<128;j++) assert(sectors[8+i][j]==128*i+j);
  for (unsigned lba=DESKTOP_HEADER-1;lba<=DESKTOP_END;lba++) {
    assert(page_log_sector(lba)==(lba>=120994312u && lba<=120995847u));
    assert(page_install_sector(lba)==(lba==120979457u ||
      (lba>=120983560u && lba<=120987655u) || (lba>=120994312u && lba<=120994319u)));
    if (lba>=PAGE_APPS+4096 && lba<PAGE_LOG)
      for (unsigned j=0;j<128;j++) assert(sectors[lba-DESKTOP_HEADER][j]==UINT32_MAX);
  }
  assert(!page_log_sector(0) && !page_log_sector(UINT32_MAX));
  assert(!page_install_sector(0) && !page_install_sector(UINT32_MAX));
  unsigned marker=120979458u+HANDOFF_SLOT;
  unsigned start=HANDOFF_SLOT ? 120995848u+(HANDOFF_SLOT-1)*6656u : 120987656u;
  for (unsigned i=DESKTOP_HEADER-1;i<=CARD_END;i++)
    assert(handoff_sector(i)==(i==marker || (i>=start && i<start+6656u)));
  assert(!handoff_sector(0) && !handoff_sector(UINT32_MAX));
  writes=0;
  assert(!handoff_install(DESKTOP_LAST,get,put_game,source,HANDOFF_LIMIT,123) && !writes);
  page_marker(sectors[1],PAGED_CRC);
  assert(!handoff_install(DESKTOP_LAST,get,put_game,source,HANDOFF_LIMIT+1,123) && !writes);
  sectors[HANDOFF_START+HANDOFF_LIMIT-DESKTOP_HEADER-1][127]=0;
  assert(!handoff_install(DESKTOP_LAST,get,put_game,source,HANDOFF_LIMIT,123) && !writes);
  sectors[HANDOFF_START+HANDOFF_LIMIT-DESKTOP_HEADER-1][127]=UINT32_MAX;
  corrupt_at=HANDOFF_START+1;
  assert(!handoff_install(DESKTOP_LAST,get,put_game,source,HANDOFF_LIMIT,123) && writes==2);
  assert(!handoff_install(DESKTOP_LAST,get,put_game,source,HANDOFF_LIMIT,123) && writes==2);
  assert(!handoff_mount(DESKTOP_LAST,get,123));
  memset(sectors[HANDOFF_START-DESKTOP_HEADER],255,1024);
  writes=0; corrupt_at=UINT32_MAX;
  assert(handoff_install(DESKTOP_LAST,get,put_game,source,HANDOFF_LIMIT,123) && writes==6657);
  assert(!handoff_install(DESKTOP_LAST,get,put_game,source,HANDOFF_LIMIT,123) && writes==6657);
  assert(!handoff_mount(DESKTOP_LAST,get,456));
  puts("Desktop slot installation and interruption checks HOLDS");
}
