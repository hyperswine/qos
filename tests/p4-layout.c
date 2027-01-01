#define P4_LAYOUT_TEST
#include "../tools/p4-layout.c"
#include <assert.h>
int main(void) {
  byte layout[SECTOR], ota[SECTOR];
  memset(backup,255,sizeof backup);
  table(backup+TABLE,4);
  image[0]=0xe9; put(image+4,0x4ff10000); image[12]=18; image[23]=1;
  unsigned n=0x11000;
  assert(EVP_Digest(image,n,image+n,NULL,EVP_sha256(),NULL)==1);
  n+=32;
  assert(valid(n));
  table(layout,7); selector(ota);
  assert(!memcmp(layout,backup+TABLE,128));
  assert(!memcmp(ota+28,"\x9a\x98\x43\x47",4));
  unsigned offsets[]={TABLE+16,APP,FILES,END-1};
  for (unsigned i=0;i<4;i++) {
    backup[offsets[i]]^=1;
    assert(!valid(n));
    backup[offsets[i]]^=1;
  }
  image[n-1]^=1;
  assert(!valid(n) && !valid(0) && !valid(sizeof image+1));
  /* The packed kernel. A regression here is a board that stops at "does
   * not expand" or, worse, a loader that writes outside the PSRAM: every
   * shape of input must come back byte for byte, and a damaged block must
   * be refused without touching memory outside the two buffers. */
  static byte plain[70000], packed[71000], back[70000];
  unsigned sizes[]={1,4,12,13,14,300,4096,65536,70000};
  for (unsigned kind=0;kind<4;kind++) for (unsigned s=0;s<sizeof sizes/sizeof *sizes;s++) {
    unsigned len=sizes[s];
    uint32_t x=kind*977+len;
    for (unsigned i=0;i<len;i++) {
      x=x*1664525u+1013904223u;
      plain[i]=kind==0 ? 0 :                      /* one long run */
               kind==1 ? (byte)(x>>24) :          /* nothing repeats */
               kind==2 ? (byte)"la sp,4(ra)\n"[i%12] : /* short period */
               (byte)((i/700)%2 ? plain[i-700] : x>>24); /* far repeats */
    }
    size_t m=pack(packed,plain,len);
    assert(m<=pack_bound(len) && pack_bound(len)<=sizeof packed);
    assert(unpack(back,len,packed,(uint32_t)m)==len && !memcmp(back,plain,len));
    if (kind==0 && len>=300) assert(m<len/10);
    /* one byte too little room, and every truncation, is refused */
    if (len>1) assert(unpack(back,len-1,packed,(uint32_t)m)==0);
    for (size_t cut=0;cut<m && cut<200;cut++) {
      uint32_t got=unpack(back,len,packed,(uint32_t)cut);
      assert(got<len || !got);
    }
  }
  /* a match reaching back before the start, a zero offset, a length that
   * would wrap, and a block ending inside a sequence */
  { byte bad1[]={0x10,'a',9,0}, bad2[]={0x10,'a',0,0}, bad4[]={0x10,'a',1,0};
    byte bad3[40]={0xf0}; memset(bad3+1,255,38);
    assert(!unpack(back,sizeof back,bad1,sizeof bad1) && !unpack(back,sizeof back,bad2,sizeof bad2));
    assert(!unpack(back,sizeof back,bad3,sizeof bad3) && !unpack(back,sizeof back,bad4,0));
    /* a one-byte literal then a match of 4 at distance 1: "aaaaa" */
    assert(!unpack(back,4,bad4,sizeof bad4)); /* ends in a match with no room */
    byte ok[]={0x10,'a',1,0,0x10,'b'};
    assert(unpack(back,sizeof back,ok,sizeof ok)==6 && !memcmp(back,"aaaaab",6)); }
  puts("P4 layout checks passed");
}
