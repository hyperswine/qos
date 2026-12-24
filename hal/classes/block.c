/* Intent: Generic BLOCK device-class FP-RISC primitives (blkPages, blkRead,
 * blkReadRange, blkWrite, blkWriteRecord, blkFlush, blkWaitInbox) dispatching
 * to any driver implementing qos_block_ops (hal/classes/block.h).
 * Invariant: wrong argument types panic (fpr_cpanic); missing disks,
 * out-of-range pages, or oversized requests fail-stop only the calling actor
 * (fpr_actor_fail) before invoking driver ops. */

/* block.c -- the BLOCK class's FP-RISC primitives, once for every driver.
 *
 * Each primitive finds the instance behind its Device (devtable_entry_of),
 * checks the arguments against the contract in block.h, and calls the
 * instance's ops. Failure rules (the virtio driver's, which they replace):
 * a wrong argument TYPE is a programming error (fpr_cpanic); a missing disk,
 * a page out of range or an oversized request fail-stops the calling actor
 * (fpr_actor_fail), as the medium's own failures do inside the ops. */
#include "fpr.h"
#include "devtable.h"
#include "block.h"

static const qos_block_ops *instance(V d, void **st);
static int is_str(V v);
static uint64_t capacity(const qos_block_ops *ops, void *st);

/* ---- FP-RISC BLOCK class surface ---- */

static V h_blkPages(V d) {
  void *st;
  const qos_block_ops *ops = instance(d, &st);
  return TAG((sw)ops->pages(st));
}

static V h_blkRead(V d, V pv) {
  void *st;
  const qos_block_ops *ops = instance(d, &st);
  if (!ISINT(pv)) fpr_cpanic("blkRead: page must be an Int");
  uint64_t pages = capacity(ops, st);
  if (UNTAG(pv) < 0 || (uint64_t)UNTAG(pv) >= pages) fpr_actor_fail("blk: page out of range");
  str_t *s = (str_t *)fpr_alloc(sizeof(str_t) + BLOCK_PAGE);
  s->tid = T_STR; s->var = 0; s->len = BLOCK_PAGE;
  ops->read(st, (uint64_t)UNTAG(pv), 1, (uint8_t *)s->bytes);
  return (V)s;
}

static V h_blkReadRange(V d, V pv, V nv) {
  void *st;
  const qos_block_ops *ops = instance(d, &st);
  if (!ISINT(pv) || !ISINT(nv) || UNTAG(pv) < 0 || UNTAG(nv) < 1 || (uint64_t)UNTAG(nv) > ops->range_max)
    fpr_actor_fail("blk: invalid page range");
  uint64_t pages = capacity(ops, st), page = (uint64_t)UNTAG(pv), count = (uint64_t)UNTAG(nv);
  if (pages < count || page > pages - count) fpr_actor_fail("blk: page out of range");
  str_t *s = (str_t *)fpr_alloc(sizeof(str_t) + count * BLOCK_PAGE);
  s->tid = T_STR; s->var = 0; s->len = count * BLOCK_PAGE;
  ops->read(st, page, (uint32_t)count, (uint8_t *)s->bytes);
  return (V)s;
}

#ifdef MPU_DESKTOP
#ifdef MPU_WINDOWS
/* One boot supervisor reads and places each record synchronously. The
 * receiver takes the block only after manifest and digest validation.
 * A refused archive is released explicitly by the supervisor. */
#ifdef MPU_HANDOFF
#include "../../bsp/spectre-mpu/overlay.h"
#define RECORD_LIMIT OVERLAY_LIMIT
static unsigned occupied, game_live;
static unsigned window_id(void *p) {
  switch ((uintptr_t)p-OVERLAY_BASE) {
    case 0: return game_live ? 7 : 1;
    case 0x140000u: return 2;
    case 0x1c0000u: return 4;
    default: return 0;
  }
}
unsigned mpu_window_size(void *p) {
  return overlay_capacity(window_id(p));
}
void mpu_release_window(void *p) {
  unsigned mask=window_id(p);
  if (!mask || (occupied&mask)!=mask || (game_live && mask!=7))
    fpr_cpanic("invalid image release");
  occupied&=~mask;
  if (mask==7) game_live=0;
}
static void *reserve_window(unsigned bytes) {
  unsigned mask=overlay_mask(bytes);
  if (!mask || (occupied&mask)) return 0;
  occupied|=mask;
  game_live=mask==7;
  return (void *)(OVERLAY_BASE+overlay_offset(mask));
}
#else
#define RECORD_LIMIT (992 * 1024)
#endif
static void *pending_image;
static str_t *pending_archive;
void *mpu_take_archive(str_t *qa) {
  if (!qa || qa!=pending_archive || fpr_current_pid()) return 0;
  void *block=pending_image;
  pending_image=0;
  pending_archive=0;
  return block;
}
static V discard_record(V ignored) {
  (void)ignored;
  void *block=mpu_take_archive(pending_archive);
#ifdef MPU_HANDOFF
  if (block) mpu_release_window(block);
#else
  if (block) buddy_free(block);
#endif
  return TAG(0);
}
FPR_FN(fpr_g_Sys_x2empuDiscardRecord, discard_record, 1);
#elif defined(MPU_HUD)
#define RECORD_LIMIT (896 * 1024)
#else
#define RECORD_LIMIT 655360
#endif
/* Single-hart, kernel-only, one foreground placement at a time. The
 * launcher's only borrow ends at placement, before the next read. Keep
 * input outside buddy so a 513 KiB archive and its relocated image do
 * not require two contiguous MiB blocks at the same time.
 * Large installed images are read directly into a single scratch string.
 * Each driver transaction still obeys range_max. The supervisor checks
 * the record against the committed QLog extent before entering here. */
static V h_blkReadRecord(V d, V pv, V nv) {
  void *st;
  const qos_block_ops *ops = instance(d, &st);
  if (!ISINT(pv) || !ISINT(nv) || UNTAG(pv)<0 || UNTAG(nv)<1 ||
      UNTAG(nv)>RECORD_LIMIT || !ops->range_max)
    fpr_actor_fail("blk: invalid image length");
  uint32_t len = (uint32_t)UNTAG(nv), n = (len + BLOCK_PAGE - 1) / BLOCK_PAGE;
  uint64_t page = (uint64_t)UNTAG(pv), pages = capacity(ops, st);
  if (pages < n || page > pages - n) fpr_actor_fail("blk: image out of range");
  if (fpr_current_pid()) fpr_actor_fail("image read is kernel-only");
#ifdef MPU_WINDOWS
  if (pending_image) fpr_actor_fail("blk: archive still borrowed");
#ifdef MPU_HANDOFF
  pending_image=reserve_window(n*BLOCK_PAGE+OVERLAY_HEADER+sizeof(str_t));
#else
  pending_image=buddy_alloc(n*BLOCK_PAGE+BLOCK_PAGE+sizeof(str_t));
#endif
  if (!pending_image) fpr_actor_fail("blk: no staging block");
#ifdef MPU_HANDOFF
  str_t *s=(str_t *)((uw)pending_image+OVERLAY_HEADER);
#else
  str_t *s=(str_t *)(((uw)pending_image+4095u)&~(uw)4095);
#endif
  pending_archive=s;
#else
  static _Alignas(16) uint8_t scratch[sizeof(str_t) + RECORD_LIMIT];
  str_t *s = (str_t *)scratch;
#endif
  s->tid = T_STR; s->var = 0; s->len = len;
  for (uint32_t i = 0; i < n;) {
    uint32_t count = n - i;
    if (count > ops->range_max) count = ops->range_max;
    ops->read(st, page+i, count, (uint8_t *)s->bytes + i*BLOCK_PAGE);
    i += count;
  }
  return (V)s;
}
FPR_FN(fpr_g_blkReadRecord, h_blkReadRecord, 3);

/* Small kernel-only QLog package extent cache keyed by committed head.
 * Populated once per head by desktop.fpr after full framing validation. */
enum { PKG_CACHE_MAX = 16, PKG_KEY_MAX = 40 };
typedef struct {
  uint32_t page, len;
  uint8_t klen;
  char key[PKG_KEY_MAX];
} pkg_ent_t;
static pkg_ent_t pkg_cache[PKG_CACHE_MAX];
static uint32_t pkg_cache_head;
static uint8_t pkg_cache_count, pkg_cache_valid;

static int pkg_match(const pkg_ent_t *e, const str_t *s) {
  if (e->klen != s->len) return 0;
  for (unsigned i = 0; i < e->klen; i++)
    if (e->key[i] != s->bytes[i]) return 0;
  return 1;
}
static V h_mpuPkgReady(V hv) {
  if (!ISINT(hv)) return TAG(0);
  return TAG(pkg_cache_valid && pkg_cache_head == (uint32_t)UNTAG(hv) ? 1 : 0);
}
static V h_mpuPkgClear(V hv) {
  if (!ISINT(hv) || fpr_current_pid()) return TAG(0);
  pkg_cache_valid = 0;
  pkg_cache_count = 0;
  pkg_cache_head = (uint32_t)UNTAG(hv);
  return TAG(1);
}
static V h_mpuPkgPut(V hv, V kv, V pv, V lv) {
  if (!ISINT(hv) || !is_str(kv) || !ISINT(pv) || !ISINT(lv) || fpr_current_pid()) return TAG(0);
  if (pkg_cache_head != (uint32_t)UNTAG(hv)) return TAG(0);
  str_t *s = (str_t *)kv;
  if (s->len == 0 || s->len > PKG_KEY_MAX) return TAG(0);
  for (unsigned i = 0; i < pkg_cache_count; i++) {
    if (pkg_match(&pkg_cache[i], s)) {
      pkg_cache[i].page = (uint32_t)UNTAG(pv);
      pkg_cache[i].len = (uint32_t)UNTAG(lv);
      return TAG(1);
    }
  }
  if (pkg_cache_count >= PKG_CACHE_MAX) return TAG(0);
  pkg_ent_t *e = &pkg_cache[pkg_cache_count++];
  e->page = (uint32_t)UNTAG(pv);
  e->len = (uint32_t)UNTAG(lv);
  e->klen = (uint8_t)s->len;
  __builtin_memcpy(e->key, s->bytes, s->len);
  return TAG(1);
}
static V h_mpuPkgCommit(V hv) {
  if (!ISINT(hv) || fpr_current_pid() || pkg_cache_head != (uint32_t)UNTAG(hv)) return TAG(0);
  pkg_cache_valid = 1;
  return TAG(1);
}
static V h_mpuPkgPage(V hv, V kv) {
  if (!ISINT(hv) || !is_str(kv) || !pkg_cache_valid || pkg_cache_head != (uint32_t)UNTAG(hv)) return TAG(0);
  str_t *s = (str_t *)kv;
  for (unsigned i = 0; i < pkg_cache_count; i++)
    if (pkg_match(&pkg_cache[i], s)) return TAG((sw)pkg_cache[i].page);
  return TAG(0);
}
static V h_mpuPkgLen(V hv, V kv) {
  if (!ISINT(hv) || !is_str(kv) || !pkg_cache_valid || pkg_cache_head != (uint32_t)UNTAG(hv)) return TAG(0);
  str_t *s = (str_t *)kv;
  for (unsigned i = 0; i < pkg_cache_count; i++)
    if (pkg_match(&pkg_cache[i], s)) return TAG((sw)pkg_cache[i].len);
  return TAG(0);
}
FPR_FN(fpr_g_Sys_x2empuPkgReady, h_mpuPkgReady, 1);
FPR_FN(fpr_g_Sys_x2empuPkgClear, h_mpuPkgClear, 1);
FPR_FN(fpr_g_Sys_x2empuPkgPut, h_mpuPkgPut, 4);
FPR_FN(fpr_g_Sys_x2empuPkgCommit, h_mpuPkgCommit, 1);
FPR_FN(fpr_g_Sys_x2empuPkgPage, h_mpuPkgPage, 2);
FPR_FN(fpr_g_Sys_x2empuPkgLen, h_mpuPkgLen, 2);
#endif

static V h_blkWrite(V d, V pv, V sv) {
  void *st;
  const qos_block_ops *ops = instance(d, &st);
  if (!ISINT(pv)) fpr_cpanic("blkWrite: page must be an Int");
  if (!is_str(sv)) fpr_cpanic("blkWrite: payload must be a String");
  str_t *s = (str_t *)sv;
  if (s->len > BLOCK_PAGE) fpr_cpanic("blkWrite: payload exceeds one page");
  uint64_t pages = capacity(ops, st);
  if (UNTAG(pv) < 0 || (uint64_t)UNTAG(pv) >= pages) fpr_actor_fail("blk: page out of range");
  ops->write_record(st, (uint64_t)UNTAG(pv), (const uint8_t *)s->bytes, (uint32_t)s->len, 0, 0);
  /* Keep the value safe to pass through an Actor Unit mailbox. */
  return V_UNIT;
}

static V h_blkWriteRecord(V d, V pv, V hv, V sv) {
  void *st;
  const qos_block_ops *ops = instance(d, &st);
  if (!ISINT(pv) || UNTAG(pv) < 0 || !is_str(hv) || !is_str(sv)) fpr_actor_fail("blk: invalid record write");
  str_t *header = (str_t *)hv, *payload = (str_t *)sv;
  if (header->len > BLOCK_PAGE || payload->len > (uw)(ops->range_max - 1) * BLOCK_PAGE)
    fpr_actor_fail("blk: record too large");
  uint64_t page = (uint64_t)UNTAG(pv), span = 1 + (payload->len + BLOCK_PAGE - 1) / BLOCK_PAGE;
  uint64_t pages = capacity(ops, st);
  if (pages < span || page > pages - span) fpr_actor_fail("blk: page out of range");
  ops->write_record(st, page, (const uint8_t *)header->bytes, (uint32_t)header->len,
                    (const uint8_t *)payload->bytes, (uint32_t)payload->len);
  return TAG((sw)(header->len + payload->len));
}

static V h_blkFlush(V d) {
  void *st;
  const qos_block_ops *ops = instance(d, &st);
  if (!ops->pages(st) || !ops->flush) return TAG(1);
  return TAG((sw)ops->flush(st));
}

/* Park the calling actor until a message arrives or `until` passes: the
 * completion wait block clients use. `until` is a std/actor deadline,
 * absolute milliseconds since boot (Sys.uptimeMs); the timebase is 10 MHz. */
static V h_blkWaitInbox(V me, V until) {
  sw ms = UNTAG(until);
  if (ms < 0 || (uint64_t)ms > UINT64_MAX / 10000) return TAG(0);
  return TAG(fpr_wait_any_until_c(me, (uint64_t)ms * 10000));
}

FPR_FN(fpr_g_blkPages, h_blkPages, 1);
FPR_FN(fpr_g_blkRead, h_blkRead, 2);
FPR_FN(fpr_g_blkReadRange, h_blkReadRange, 3);
FPR_FN(fpr_g_blkWrite, h_blkWrite, 3);
FPR_FN(fpr_g_blkWriteRecord, h_blkWriteRecord, 4);
FPR_FN(fpr_g_blkFlush, h_blkFlush, 1);
FPR_FN(fpr_g_blkWaitInbox, h_blkWaitInbox, 2);

/* ---- Helpers ---- */

static const qos_block_ops *instance(V d, void **st) {
  if (ISINT(d) || !d || TID(d) != T_DEVICE) fpr_cpanic("blk: not a Device");
  const devtable_entry_t *e = devtable_entry_of(d);
  if (e->cls != FPR_DEV_BLOCK || !e->ops) fpr_cpanic("blk: not a block device");
  const qos_block_ops *ops = (const qos_block_ops *)e->ops;
  if (ops->version != QOS_BLOCK_OPS_VERSION) fpr_cpanic("blk: driver built for another block contract");
  *st = e->state;
  return ops;
}

static int is_str(V v) { return !ISINT(v) && v && TID(v) == T_STR; }

static uint64_t capacity(const qos_block_ops *ops, void *st) {
  uint64_t n = ops->pages(st);
  if (!n) fpr_actor_fail("blk: no disk");
  return n;
}
