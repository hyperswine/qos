/* ramfs.c -- the in-memory file tree of ramfs.h.
 *
 * A flat table of nodes, each holding its whole path: lookups compare
 * strings, a directory's listing scans the table. That is quadratic in the
 * number of names, and a server's data folder holds a handful. A removed
 * file that is still open lives until its last handle closes, as on POSIX. */
#include "ramfs.h"
#include <stddef.h>

#ifdef RAMFS_HOST
#include <stdlib.h>
#define rf_take(n) malloc(n)
#define rf_resize(p, n) realloc(p, n)
#define rf_give(p) free(p)
#else
void *buddy_alloc(unsigned long bytes);
void *buddy_realloc(void *p, unsigned long bytes);
void buddy_free(void *p);
/* the allocator's calls take a block: nothing is a case of ours */
static void *rf_resize(void *p, unsigned long n) { return p ? buddy_realloc(p, n) : buddy_alloc(n); }
static void rf_give(void *p) { if (p) buddy_free(p); }
#define rf_take(n) buddy_alloc(n)
#endif

typedef struct node {
  char *path;   /* normal form, NUL-terminated; NULL once removed */
  uint32_t plen;
  uint8_t dir;
  uint8_t *data;
  uint32_t len, cap, mtime, opens;
} node;
typedef struct { node *n; uint32_t at; uint8_t reads, writes, append; } handle;

static node **nodes;
static uint32_t node_n, node_cap;
static handle *handles;
static uint32_t handle_cap;
#ifdef P4_PERSIST
static int pending;
#endif
static uint32_t (*clock_s)(void);

static uint32_t stamp(void) { return clock_s ? clock_s() : 0; }
static uint32_t length(const char *s) { uint32_t n = 0; while (s[n]) n++; return n; }
static int same(const char *a, const char *b, uint32_t n) { for (uint32_t i = 0; i < n; i++) if (a[i] != b[i]) return 0; return 1; }
static void copy(void *to, const void *from, uint32_t n) { for (uint32_t i = 0; i < n; i++) ((uint8_t *)to)[i] = ((const uint8_t *)from)[i]; }

/* The normal form of a path, in fresh memory: components joined by one "/",
 * none at either end. NULL with *why set otherwise. */
static char *normal(const char *path, uint32_t *len, int *why) {
  uint32_t n = length(path), k = 0;
  char *out = rf_take(n + 1);
  if (!out) { *why = RF_ENOMEM; return 0; }
  for (uint32_t i = 0; i < n;) {
    while (i < n && path[i] == '/') i++;
    uint32_t start = i;
    while (i < n && path[i] != '/') i++;
    uint32_t part = i - start;
    if (!part || (part == 1 && path[start] == '.')) continue;
    if (part == 2 && path[start] == '.' && path[start + 1] == '.') { rf_give(out); *why = RF_EINVAL; return 0; }
    if (k) out[k++] = '/';
    copy(out + k, path + start, part);
    k += part;
  }
  out[k] = 0;
  *len = k;
  return out;
}

static node *find(const char *path, uint32_t len) {
  for (uint32_t i = 0; i < node_n; i++)
    if (nodes[i]->path && nodes[i]->plen == len && same(nodes[i]->path, path, len)) return nodes[i];
  return 0;
}

/* 0 when the folder a path sits in exists (the root always does) */
static int parent_ok(const char *path, uint32_t len) {
  uint32_t cut = len;
  while (cut && path[cut - 1] != '/') cut--;
  if (!cut) return 0;
  node *p = find(path, cut - 1);
  return !p ? RF_ENOENT : p->dir ? 0 : RF_ENOTDIR;
}

/* takes ownership of path */
static node *create(char *path, uint32_t len, int dir, int *why) {
  if (node_n == node_cap) {
    uint32_t cap = node_cap ? node_cap * 2 : 16;
    node **grown = rf_resize(nodes, cap * sizeof *grown);
    if (!grown) { *why = RF_ENOMEM; return 0; }
    nodes = grown;
    node_cap = cap;
  }
  node *n = rf_take(sizeof *n);
  if (!n) { *why = RF_ENOMEM; return 0; }
  *n = (node){path, len, (uint8_t)dir, 0, 0, 0, stamp(), 0};
  nodes[node_n++] = n;
  return n;
}

static void release(node *n) {
  if (n->path || n->opens) return;
  for (uint32_t i = 0; i < node_n; i++)
    if (nodes[i] == n) { nodes[i] = nodes[--node_n]; break; }
  rf_give(n->data);
  rf_give(n);
}

static void unlink_node(node *n) {
  rf_give(n->path);
  n->path = 0;
  release(n);
}

static int has_children(const node *d) {
  for (uint32_t i = 0; i < node_n; i++) {
    const node *n = nodes[i];
    if (!n->path || n->plen <= d->plen) continue;
    if (!d->plen || (same(n->path, d->path, d->plen) && n->path[d->plen] == '/')) return 1;
  }
  return 0;
}

const char *rf_error(int code) {
  switch (code) {
    case RF_EIO: return "Input/output error";
    case RF_ENOSPC: return "No space left on device";
    case RF_ENOENT: return "No such file or directory";
    case RF_EEXIST: return "File exists";
    case RF_ENOTDIR: return "Not a directory";
    case RF_EISDIR: return "Is a directory";
    case RF_ENOTEMPTY: return "Directory not empty";
    case RF_EBADF: return "Bad file descriptor";
    case RF_ENOMEM: return "Cannot allocate memory";
    case RF_EACCES: return "Permission denied";
    default: return "Invalid argument";
  }
}

void rf_clock(uint32_t (*seconds)(void)) { clock_s = seconds; }

int rf_stat(const char *path, int *kind, uint32_t *size, uint32_t *mtime) {
  uint32_t len; int why = 0;
  char *p = normal(path, &len, &why);
  if (!p) return why;
  if (!len) { rf_give(p); *kind = RF_DIR; *size = 0; *mtime = 0; return 0; }
  node *n = find(p, len);
  rf_give(p);
  if (!n) return RF_ENOENT;
  *kind = n->dir ? RF_DIR : RF_FILE;
  *size = n->len;
  *mtime = n->mtime;
  return 0;
}

int rf_mkdir(const char *path) {
  uint32_t len; int why = 0;
  char *p = normal(path, &len, &why);
  if (!p) return why;
  if (!len) { rf_give(p); return 0; }
  node *n = find(p, len);
  if (n) { rf_give(p); return n->dir ? 0 : RF_EEXIST; }
  why = parent_ok(p, len);
  if (why || !create(p, len, 1, &why)) { rf_give(p); return why; }
  return 0;
}

int rf_remove(const char *path) {
  uint32_t len; int why = 0;
  char *p = normal(path, &len, &why);
  if (!p) return why;
  node *n = len ? find(p, len) : 0;
  rf_give(p);
  if (!len) return RF_EINVAL;
  if (!n) return RF_ENOENT;
  if (n->dir && has_children(n)) return RF_ENOTEMPTY;
  unlink_node(n);
  return 0;
}

int rf_rename(const char *from, const char *to) {
  uint32_t flen, tlen; int why = 0;
  char *f = normal(from, &flen, &why);
  if (!f) return why;
  char *t = normal(to, &tlen, &why);
  if (!t) { rf_give(f); return why; }
  node *src = flen ? find(f, flen) : 0, *dst = tlen ? find(t, tlen) : 0;
  if (!flen || !tlen) why = RF_EINVAL;
  else if (!src) why = RF_ENOENT;
  else if ((why = parent_ok(t, tlen)) != 0) {}
  else if (src == dst) {}
  else if (dst && dst->dir != src->dir) why = dst->dir ? RF_EISDIR : RF_ENOTDIR;
  else if (dst && dst->dir && has_children(dst)) why = RF_ENOTEMPTY;
  /* a directory cannot move into itself */
  else if (src->dir && tlen > flen && same(t, f, flen) && t[flen] == '/') why = RF_EINVAL;
  if (why || src == dst) { rf_give(f); rf_give(t); return why; }
  if (src->dir) {
    /* New paths for everything under it are built first, so that running
     * out of memory part way leaves the tree as it was. */
    uint32_t moved = 0;
    for (uint32_t i = 0; i < node_n; i++) {
      node *n = nodes[i];
      if (n->path && n->plen > flen && same(n->path, f, flen) && n->path[flen] == '/') moved++;
    }
    char **fresh = moved ? rf_take(moved * sizeof *fresh) : 0;
    if (moved && !fresh) { rf_give(f); rf_give(t); return RF_ENOMEM; }
    uint32_t k = 0;
    for (uint32_t i = 0; i < node_n && !why; i++) {
      node *n = nodes[i];
      if (!(n->path && n->plen > flen && same(n->path, f, flen) && n->path[flen] == '/')) continue;
      char *q = rf_take(tlen + n->plen - flen + 1);
      if (!q) { why = RF_ENOMEM; break; }
      copy(q, t, tlen);
      copy(q + tlen, n->path + flen, n->plen - flen + 1);
      fresh[k++] = q;
    }
    if (why) { while (k) rf_give(fresh[--k]); rf_give(fresh); rf_give(f); rf_give(t); return why; }
    k = 0;
    for (uint32_t i = 0; i < node_n; i++) {
      node *n = nodes[i];
      if (!(n->path && n->plen > flen && same(n->path, f, flen) && n->path[flen] == '/')) continue;
      rf_give(n->path);
      n->plen = tlen + n->plen - flen;
      n->path = fresh[k++];
    }
    rf_give(fresh);
  }
  if (dst) unlink_node(dst);
  rf_give(src->path);
  src->path = t;
  src->plen = tlen;
  src->mtime = stamp();
  rf_give(f);
  return 0;
}

int rf_list(const char *path, void (*each)(void *ctx, const char *name, uint32_t len), void *ctx) {
  uint32_t len; int why = 0;
  char *p = normal(path, &len, &why);
  if (!p) return why;
  node *d = len ? find(p, len) : 0;
  if (len && !d) { rf_give(p); return RF_ENOENT; }
  if (d && !d->dir) { rf_give(p); return RF_ENOTDIR; }
  uint32_t skip = len ? len + 1 : 0;
  /* In order without a sort buffer: repeatedly the least name above the
   * last one given. */
  const node *last = 0;
  for (;;) {
    const node *best = 0;
    for (uint32_t i = 0; i < node_n; i++) {
      const node *n = nodes[i];
      if (!n->path || n->plen <= skip) continue;
      if (len && !(same(n->path, p, len) && n->path[len] == '/')) continue;
      const char *name = n->path + skip;
      uint32_t nl = n->plen - skip, direct = 1;
      for (uint32_t j = 0; j < nl; j++) if (name[j] == '/') { direct = 0; break; }
      if (!direct) continue;
#define BELOW(a, an, b, bn) ({ uint32_t m = an < bn ? an : bn, j = 0; while (j < m && (uint8_t)a[j] == (uint8_t)b[j]) j++; j < m ? (uint8_t)a[j] < (uint8_t)b[j] : an < bn; })
      if (last && !BELOW((last->path + skip), (last->plen - skip), name, nl)) continue;
      if (!best || BELOW(name, nl, (best->path + skip), (best->plen - skip))) best = n;
    }
    if (!best) break;
    each(ctx, best->path + skip, best->plen - skip);
    last = best;
  }
  rf_give(p);
  return 0;
}

static handle *held(int h) { return h >= 0 && (uint32_t)h < handle_cap && handles[h].n ? &handles[h] : 0; }

int rf_open(const char *path, const char *mode) {
  int r = !(mode[0] == 'r' && !mode[1]) ? 0 : 1, both = mode[0] == 'r' && mode[1] == 'w' && !mode[2];
  int w = mode[0] == 'w' && !mode[1], a = mode[0] == 'a' && !mode[1], x = mode[0] == 'x' && !mode[1];
  if (!r && !both && !w && !a && !x) return RF_EINVAL;
  uint32_t len; int why = 0;
  char *p = normal(path, &len, &why);
  if (!p) return why;
  node *n = len ? find(p, len) : 0;
  if (!len || (n && n->dir)) { rf_give(p); return RF_EISDIR; }
  if (n && x) { rf_give(p); return RF_EEXIST; }
  uint32_t slot = 0;
  while (slot < handle_cap && handles[slot].n) slot++;
  if (slot == handle_cap) {
    uint32_t cap = handle_cap ? handle_cap * 2 : 8;
    handle *grown = rf_resize(handles, cap * sizeof *grown);
    if (!grown) { rf_give(p); return RF_ENOMEM; }
    for (uint32_t i = handle_cap; i < cap; i++) grown[i].n = 0;
    handles = grown;
    handle_cap = cap;
  }
#ifdef P4_PERSIST
  int changed = w || !n;
#endif
  if (!n) {
    if (r) { rf_give(p); return RF_ENOENT; }
    why = parent_ok(p, len);
    if (why || !(n = create(p, len, 0, &why))) { rf_give(p); return why; }
  } else {
    rf_give(p);
    if (w) { n->len = 0; n->mtime = stamp(); }
  }
#ifdef P4_PERSIST
  if (changed) pending = 1;
#endif
  n->opens++;
  handles[slot] = (handle){n, 0, (uint8_t)(r || both), (uint8_t)!r, (uint8_t)a};
  return (int)slot;
}

int rf_read(int h, void *into, uint32_t max) {
  handle *f = held(h);
  if (!f || !f->reads) return RF_EBADF;
  uint32_t left = f->at < f->n->len ? f->n->len - f->at : 0, k = max < left ? max : left;
  copy(into, f->n->data + f->at, k);
  f->at += k;
  return (int)k;
}

int rf_write(int h, const void *from, uint32_t count) {
  handle *f = held(h);
  if (!f || !f->writes) return RF_EBADF;
  node *n = f->n;
  uint32_t at = f->append ? n->len : f->at;
  if (count > 0x7fffffffu - at) return RF_EINVAL; /* the count returned is an int */
  uint32_t end = at + count;
  if (end > n->cap) {
    uint32_t cap = n->cap ? n->cap : 256;
    while (cap < end) cap *= 2;
    uint8_t *grown = rf_resize(n->data, cap);
    if (!grown) return RF_ENOMEM;
    n->data = grown;
    n->cap = cap;
  }
  for (uint32_t i = n->len; i < at; i++) n->data[i] = 0; /* a write past the end leaves zeros between */
  copy(n->data + at, from, count);
  if (end > n->len) n->len = end;
#ifdef P4_PERSIST
  pending = 1;
#endif
  f->at = end;
  n->mtime = stamp();
  return (int)count;
}

int rf_seek(int h, uint32_t at) {
  handle *f = held(h);
  if (!f) return RF_EBADF;
  if (at > 0x7fffffffu) return RF_EINVAL;
  f->at = at;
  return (int)at;
}

int rf_size(int h, uint32_t *size) {
  handle *f = held(h);
  if (!f) return RF_EBADF;
  *size = f->n->len;
  return 0;
}

int rf_close(int h) {
  handle *f = held(h);
  if (!f) return RF_EBADF;
  node *n = f->n;
  f->n = 0;
  n->opens--;
  release(n);
  return 0;
}

#ifdef P4_PERSIST
#include "../esp32p4/store.inc"
int rf_checkpoint(int h) {
  handle *f = held(h);
  return !f ? RF_EBADF : f->writes && pending ? p4_save() : 0;
}
/* Writeback. A program that appends to a file it keeps open and never
 * syncs (std/store's shards under Logbook) would otherwise have its data
 * in RAM only, for as long as the board runs: here there is no operating
 * system underneath to write it out later. So the board's polling loop
 * calls this, and a change that has waited P4_WRITEBACK_MS is saved with
 * everything else. A reset inside that time loses the change, as a power
 * cut loses unsynced data anywhere; a program that must know calls sync.
 *
 * The time is a trade against the flash, which has no wear levelling: a
 * program writing without pause causes one save per interval, alternating
 * between the two banks, so with sectors good for 100,000 erases the
 * default 5 s gives about 11 days of continuous writing. Logbook writes
 * when someone adds or edits an entry.
 * Returns 0 when nothing was due or the save worked, else p4_save's error. */
#ifndef P4_WRITEBACK_MS
#define P4_WRITEBACK_MS 5000u
#endif
int p4_writeback(uint32_t now_ms) {
  static int waiting;
  static uint32_t since;
  if (!pending) { waiting = 0; return 0; }
  if (!waiting) { waiting = 1; since = now_ms; return 0; }
  if ((uint32_t)(now_ms - since) < P4_WRITEBACK_MS) return 0;
  waiting = 0;
  return p4_save();
}
#endif
