/* Exercise the resident IMAGE archive restoration with ordinary host RAM.
 * In particular the source overlaps the destination, data is mutable and
 * BSS clearing overwrites all of the original relocation directory. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "../bsp/spectre-mpu/game_volume.h"
static _Alignas(4096) unsigned char storage[GAME_BYTES];
#undef GAME_BASE
#define GAME_BASE ((uintptr_t)storage)
typedef uint32_t uw;
typedef struct { uw tid, var, len; unsigned char bytes[]; } str_t;
#include "../bsp/spectre-mpu/game_slot.h"

static void put(unsigned char *p, uint32_t v) {
    for (int i=0;i<4;i++) p[i]=(unsigned char)(v>>(8*i));
}
int main(void) {
    enum { prefix=816, size=100000, relo=prefix+size, n=12, mem=size+65536 };
    str_t *qa=(str_t *)(storage+4080);
    qa->len=relo+n;
    unsigned char *q=qa->bytes;
    for(unsigned i=0;i<relo;i++) q[i]=(unsigned char)(31*i+7);
    put(q+relo,0);
    put(q+relo+4,4033);
    put(q+relo+8,size-4);
    static unsigned char before[relo+n];
    memcpy(before,q,sizeof before);
    assert(!slot_prepare(qa,3,size,relo,n,mem));
    assert(!slot_prepare(qa,prefix,size,relo,n,mem+GAME_BYTES));
    assert(!slot_prepare(qa,prefix,size,relo,n-1,mem));
    assert(!slot_prepare(qa,prefix,size,relo,n,size-1));
    put(q+relo+4,UINT32_MAX);
    assert(!slot_prepare(qa,prefix,size,relo,n,mem));
    put(q+relo+4,4033);
    for(unsigned k=0;k<3;k++) {
        assert(!memcmp(q,before,sizeof before));
        assert(slot_prepare(qa,prefix,size,relo,n,mem));
        assert(!slot_prepare(qa,prefix,size,relo,n,mem));
        memmove(GAME_IMG,q+prefix,size);
        memset(GAME_IMG+size,0,mem-size);
        for(unsigned j=0;j<n;j+=4) {
            unsigned char *p=GAME_IMG+slot_word(slot.backup+j);
            put(p,slot_word(p)+(uint32_t)(uintptr_t)GAME_IMG);
        }
        memset(GAME_IMG+size-GAME_SAVE,0xcd,GAME_SAVE);
        slot_restore();
        assert(!memcmp(q,before,sizeof before));
    }
}
