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
  puts("P4 layout checks passed");
}
