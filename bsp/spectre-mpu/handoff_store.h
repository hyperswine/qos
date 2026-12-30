#pragma once
#include "page_store.h"
/* C never overlaps either desktop volume or the writable journal. Its
 * index contains one sector offset and compressed byte count per page. */
/* A slot is written once. Slot 0 lies inside the first reservation. A new
 * set of apps takes the next slot, behind that reservation, and leaves the
 * older ones bootable by the kernels pinned to them. */
#ifndef HANDOFF_SLOT
#define HANDOFF_SLOT 0
#endif
#define HANDOFF_LIMIT 6656u
#define HANDOFF_MARKER (DESKTOP_HEADER+2u+HANDOFF_SLOT)
#if HANDOFF_SLOT == 0
#define HANDOFF_START (PAGE_APPS+DESKTOP_APP_BLOCKS)
_Static_assert(HANDOFF_START+HANDOFF_LIMIT==PAGE_LOG,"game region");
#else
#define HANDOFF_START (DESKTOP_END+(HANDOFF_SLOT-1)*HANDOFF_LIMIT)
#endif
_Static_assert(HANDOFF_MARKER<DESKTOP_BLOCK && HANDOFF_START+HANDOFF_LIMIT<=DESKTOP_LAST,"no such slot");
#define HANDOFF_PAGES 1536u
#define HANDOFF_INDEX (HANDOFF_PAGES/128u)
#define PAGED_CRC 0x2aecb05eu
_Static_assert(HANDOFF_PAGES*8<=PAGE_INDEX,"virtual device overlap");
static inline int handoff_sector(uint32_t lba) {
  return lba==HANDOFF_MARKER || lba-HANDOFF_START<HANDOFF_LIMIT;
}
static void handoff_marker(uint32_t *data,unsigned n,uint32_t crc) {
  desktop_marker(data,crc);
  data[0]=0x33574451u;
  data[3]=HANDOFF_START;
  data[4]=n;
  data[7]=HANDOFF_PAGES;
}
static inline unsigned handoff_mount(unsigned last,card_read get,uint32_t crc) {
  uint32_t data[128],expected[128];
  if (!page_mounted(last,get,PAGED_CRC) || !get(HANDOFF_MARKER,data)) return 0;
  unsigned n=data[4];
  if (n<=HANDOFF_INDEX || n>HANDOFF_LIMIT) return 0;
  handoff_marker(expected,n,crc);
  return desktop_match(data,expected) ? n : 0;
}
static inline int handoff_install(unsigned last,card_read get,card_write put,
                                  card_source source,unsigned n,uint32_t crc) {
  uint32_t data[128],check[128];
  if (n<=HANDOFF_INDEX || n>HANDOFF_LIMIT || !page_mounted(last,get,PAGED_CRC)) return 0;
  for (unsigned i=HANDOFF_MARKER;i<DESKTOP_BLOCK;i++) if (!erased_sector(get,i)) return 0;
  for (unsigned i=HANDOFF_START;i<HANDOFF_START+HANDOFF_LIMIT;i++) if (!erased_sector(get,i)) return 0;
  for (unsigned i=0;i<n;i++) {
    source(i,data);
    if (!put(HANDOFF_START+i,data) || !get(HANDOFF_START+i,check) || !desktop_match(data,check)) return 0;
  }
  handoff_marker(data,n,crc);
  return put(HANDOFF_MARKER,data) && handoff_mount(last,get,crc)==n;
}

/* LZ4 raw block subset, no external dictionary. Both lengths and offsets
 * are hostile even on a CRC-pinned card. Accept only a complete page. */
static int run_length(const uint8_t **p,const uint8_t *end,unsigned *len) {
  if (*len!=15) return 1;
  unsigned next;
  do {
    if (*p==end) return 0;
    next=*(*p)++;
    *len+=next;
  } while (next==255);
  return *len<=4096;
}
static int unpack_page(uint8_t *out,const uint8_t *p,unsigned n) {
  if (!n || n>4096) return 0;
  if (n==4096) { __builtin_memcpy(out,p,n); return 1; }
  const uint8_t *end=p+n;
  unsigned used=0;
  while (p<end) {
    unsigned token=*p++,lit=token>>4,match=token&15;
    if (!run_length(&p,end,&lit) || lit>(unsigned)(end-p) || lit>4096-used) return 0;
    if (lit) __builtin_memcpy(out+used,p,lit);
    p+=lit; used+=lit;
    if (p==end) return used==4096;
    if (end-p<2) return 0;
    unsigned back=p[0]+256u*p[1];
    p+=2;
    if (!back || back>used || !run_length(&p,end,&match) || match+4>4096-used) return 0;
    uint8_t *dst=out+used;
    used+=match+4;
    uint8_t *stop=out+used;
    /* Forward overlap is deliberate. Each aligned word is fully
     * available before its store, even for a repeating four-byte run. */
    if (match>=8 && !(back&3)) {
      typedef uint32_t __attribute__((may_alias)) word;
      while ((uintptr_t)dst&3) { *dst=*(dst-back); dst++; }
      do {
        *(word *)dst=*(const word *)(dst-back);
        dst+=4;
      } while (stop-dst>=4);
    }
    while (dst!=stop) { *dst=*(dst-back); dst++; }
  }
  return 0;
}
typedef struct {
  uint32_t index[HANDOFF_PAGES],raw[1024];
  unsigned sectors,cached;
} handoff_disk;
/* Direct reads share only the compressed scratch area with the sector
 * path. Never retain a pointer into the caller's page. */
static inline int handoff_page(handoff_disk *d,card_read get,unsigned i,uint8_t *out) {
  if (i>=HANDOFF_PAGES || d->sectors<=HANDOFF_INDEX || d->sectors>HANDOFF_LIMIT) return 0;
  unsigned v=d->index[i],off=v&65535,n=v>>16,blocks=(n+511)/512;
  if (!v) { __builtin_memset(out,0,4096); return 1; }
  if (!n || n>4096 || off<HANDOFF_INDEX || off>d->sectors-blocks) return 0;
  for (unsigned j=0;j<blocks;j++)
    if (!get(HANDOFF_START+off+j,d->raw+j*128)) return 0;
  return unpack_page(out,(uint8_t *)d->raw,n);
}
/* One dedicated cache per disk for callers that need individual sectors.
 * Page-only builds can discard both the function and its 4 KiB cache. */
static inline int handoff_read(handoff_disk *d,uint8_t cache[4096],card_read get,
                               unsigned sector,uint8_t *out) {
  unsigned i=sector/8;
  if (i>=HANDOFF_PAGES || d->sectors<=HANDOFF_INDEX || d->sectors>HANDOFF_LIMIT) return 0;
  if (d->cached!=i+1) {
    d->cached=0;
    if (!handoff_page(d,get,i,cache)) return 0;
    d->cached=i+1;
  }
  __builtin_memcpy(out,cache+512*(sector%8),512);
  return 1;
}
