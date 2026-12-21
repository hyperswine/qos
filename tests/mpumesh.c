/* Exercise the production binner off board. Pass the baked unit files as
 * arguments, excluding the unitsN banks and stats.json. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SURFACE_TEST 1
#define MPU_GAME 1
#include "../bsp/spectre-mpu/surface.c"

static uint32_t scratch[256*32];
static unsigned char model[64][1024];
static unsigned lengths[64];
static void add(int i, int lod, int x, int y) {
    unsigned char *p=model[i], *limit=p+lengths[i];
    for (int j=0; j<=lod; ++j) {
        assert(limit-p >= 2);
        unsigned n=2+3*(p[0]+p[1]);
        assert((unsigned)(limit-p)>=n);
        if (j==lod) assert(enqueue(6,x,y,32+16*lod,192,p,n));
        p+=n;
    }
}
static int tiles(void) {
    for (int y=0;y<600;y+=60) for (int x=0;x<1024;x+=128) {
        int n=directory(scratch,x,y);
        if (n<0) return 0;
        for(int i=0;i<n;++i) {
            uint32_t *p=scratch+32*i;
            assert(p[11]==(unsigned)(i+1)*256);
            assert((p[1]&3)==0 && ((p[1]>>16)&255)<128 && (p[1]>>24)<60);
        }
    }
    return 1;
}
int main(int argc, char **argv) {
    assert(argc>=21 && argc<=65);
    for(int i=0;i<argc-1;++i) {
        FILE *f=fopen(argv[i+1],"rb");
        assert(f);
        lengths[i]=fread(model[i],1,sizeof model[i],f);
        assert(feof(f) && !ferror(f));
        fclose(f);
    }
    for(int lod=0;lod<3;++lod) {
        unsigned high=0,commands=0,tri=0;
        for(int k=0;k<argc-1;k++) {
            begin_frame();
            assert(enqueue(256,0,0,1024,600,NULL,0));
            for(int i=0;i<20;i++) {
                int x=24+196*(i%5),y=80+80*(i/5);
                add((i+k)%(argc-1),lod,x,y);
                assert(enqueue(496,x,y,64,4,NULL,0));
                assert(enqueue(2,x+70,y,0,0,(const uint8_t *)"Unit 24",7));
                assert(enqueue(2,x+70,y+28,0,0,(const uint8_t *)"12/12",5));
            }
            assert(tiles() && faces>0 && faces<=960);
            if (faces>tri) tri=faces;
            if (submitted>commands) commands=submitted;
            if (biggest_tile>high) high=biggest_tile;
        }
        printf("lod %d faces %u peak tile %u commands %u\n",lod,tri,high,commands);
    }
    for(int lod=2;lod>=0;lod-=2) {
        begin_frame();
        for(int i=0;i<20;i++) add(i,lod,0,0);
        assert(tiles()==(lod==0));
    }
    begin_frame();
    unsigned char bad[]={3,1,0,0,1,63,0,1,0,63,1,0,1,3};
    assert(!enqueue(6,0,0,64,0,bad,sizeof bad));
    bad[13]=2; bad[2]=64;
    assert(!enqueue(6,0,0,64,0,bad,sizeof bad));
    bad[2]=0;
    assert(!enqueue(6,0,0,64,0,bad,sizeof bad-1));
    for(int i=0;i<20*48 && i<CAP;i++) assert(enqueue(6,0,0,64,0,bad,sizeof bad));
    assert(!enqueue(6,0,0,64,0,bad,sizeof bad));
    puts("mesh limits and fallback hold");
}
