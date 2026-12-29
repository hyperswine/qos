/* Included by ramfs.c for the persistent P4 build. Two independent snapshots.
 * The last programmed word publishes the new generation. No mapped reads. */
#include "store.h"
enum { BANK = P4_CAPACITY/2, MAGIC = 0x31534651 };
typedef struct { uint32_t marker, crc, generation, size; } header;
typedef struct { uint32_t path, size, dir, mtime; } record;
static p4_io flash;
static uint32_t current, generation;
static int mounted, failed;
void p4_bind(p4_io service) { flash = service; }

static uint32_t checksum(const header *h) {
  const uint8_t *p = (const uint8_t *)h;
  uint32_t c = ~0u;
  for (unsigned i=8; i<h->size; i++) {
    c ^= p[i];
    for (unsigned j=0; j<8; j++) c = (c>>1) ^ ((0u-(c&1)) & 0xedb88320u);
  }
  return ~c;
}
static int transfer(unsigned op, uint32_t at, void *buf, uint32_t n) {
  uint8_t *p = buf;
  while (n) {
    unsigned k = 256 - (at & 255);
    if (k > n) k = n;
    if (flash(op,at,p,k)) return RF_EIO;
    at += k; p += k; n -= k;
  }
  return 0;
}
static unsigned padded(unsigned n) { return (n+3) & ~3u; }

static int restore_tree(header *h) {
  unsigned at = sizeof *h;
  while (at < h->size) {
    record r;
    if (h->size-at < sizeof r) return RF_EIO;
    copy(&r,(uint8_t *)h+at,sizeof r);
    at += sizeof r;
    if (!r.path || r.path >= h->size-at || r.size > h->size-at-r.path-1 ||
        r.dir > 1 || (r.dir && r.size)) return RF_EIO;
    char *name = (char *)h+at;
    if (name[r.path] || length(name)!=r.path || find(name,r.path)) return RF_EIO;
    int why = 0;
    uint32_t len;
    char *path = normal(name,&len,&why);
    if (!path) return why;
    if (len!=r.path || !same(path,name,len)) { rf_give(path); return RF_EIO; }
    node *n = create(path,len,r.dir,&why);
    if (!n) { rf_give(path); return why; }
    n->mtime = r.mtime;
    if (r.size) {
      n->data = rf_take(r.size);
      if (!n->data) return RF_ENOMEM;
      copy(n->data,name+r.path+1,r.size);
      n->len = n->cap = r.size;
    }
    at += padded(r.path+1+r.size);
  }
  /* Removal may have reordered parents and children. */
  for (unsigned i=0; i<node_n; i++)
    if (parent_ok(nodes[i]->path,nodes[i]->plen)) return RF_EIO;
  return 1;
}

/* 0 virgin, 1 restored, negative on error. Never seed over corruption. */
int p4_mount(void) {
  if (!flash || mounted || node_n) return RF_EIO;
  header *best = 0;
  int corrupt = 0, rc = RF_EIO;
  for (unsigned base=0; base<P4_CAPACITY; base+=BANK) {
    header h;
    if (transfer(P4_READ,base,&h,sizeof h)) goto out;
    if (h.marker == UINT32_MAX) continue;
    if (h.marker!=MAGIC || h.size<sizeof h || h.size>BANK || (h.size&3)) {
      corrupt = 1; continue;
    }
    header *candidate = rf_take(h.size);
    if (!candidate) { rc = RF_ENOMEM; goto out; }
    *candidate = h;
    if (transfer(P4_READ,base+sizeof h,candidate+1,h.size-sizeof h)) {
      rf_give(candidate); goto out;
    }
    if (checksum(candidate)!=h.crc) { corrupt = 1; rf_give(candidate); continue; }
    if (!best || (int32_t)(h.generation-best->generation)>0) {
      rf_give(best); best = candidate; current = base;
    } else rf_give(candidate);
  }
  if (!best && corrupt) goto out;
  generation = best ? best->generation : 0;
  rc = best ? restore_tree(best) : 0;
  mounted = rc>=0;
out:
  rf_give(best);
  return rc;
}

static int publish(header *h) {
  unsigned base = current ^ BANK;
  for (unsigned i=0; i<h->size; i+=P4_SECTOR)
    if (flash(P4_ERASE,base+i,0,P4_SECTOR)) return RF_EIO;
  if (transfer(P4_WRITE,base+4,&h->crc,h->size-4)) return RF_EIO;
  uint8_t check[256];
  for (unsigned i=0; i<h->size; i+=sizeof check) {
    unsigned n = h->size-i;
    if (n>sizeof check) n = sizeof check;
    if (transfer(P4_READ,base+i,check,n) ||
        !same((char *)check,(char *)h+i,n)) return RF_EIO;
  }
  uint32_t mark = MAGIC;
  if (transfer(P4_WRITE,base,&mark,4) || transfer(P4_READ,base,&mark,4) ||
      mark!=MAGIC) return RF_EIO;
  current = base;
  generation = h->generation;
  return 0;
}

int p4_save(void) {
  if (!mounted || failed) return RF_EIO;
  unsigned size = sizeof(header);
  for (unsigned i=0; i<node_n; i++) {
    node *n = nodes[i];
    if (!n->path) continue;
    if (n->len>BANK || n->plen>BANK) return RF_ENOSPC;
    size += sizeof(record)+padded(n->plen+1+n->len);
    if (size>BANK) return RF_ENOSPC;
  }
  header *h = rf_take(size);
  if (!h) return RF_ENOMEM;
  *h = (header){UINT32_MAX,0,generation+1,size};
  uint8_t *p = (uint8_t *)(h+1);
  for (unsigned i=0; i<node_n; i++) {
    node *n = nodes[i];
    if (!n->path) continue;
    record r = {n->plen,n->len,n->dir,n->mtime};
    copy(p,&r,sizeof r); p += sizeof r;
    copy(p,n->path,n->plen+1); p += n->plen+1;
    copy(p,n->data,n->len); p += n->len;
    while ((uintptr_t)p&3) *p++ = 0;
  }
  h->crc = checksum(h);
  int rc = publish(h);
  rf_give(h);
  if (rc) failed = 1;
  else pending = 0;
  return rc;
}
