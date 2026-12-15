/* Intent: Virtio-blk MMIO block driver (legacy v1 and modern v2) for QEMU virt,
 * implementing the qos_block_ops vtable (hal/classes/block.h) and native budget
 * controls (blkBudgetGet/blkBudgetSet) over 4 KiB pages.
 * Invariant: one request in flight; DMA buffers stay reserved across caller
 * death or timeout (orphan/reclaim/confirmed-reset state machine via
 * blockpolicy.h) and move terminally to OFFLINE if reset fails. Nothing halts
 * the machine; errors fail-stop only the calling actor. */

/* blk.c — virtio-blk page transfers and DMA ownership mechanism.
 *
 * The contract is deliberately dumb: the disk is an array of 4 KiB PAGES
 * (8 virtio sectors each), read and written whole. No log, no records, no
 * index, no files — every one of those is POLICY and lives in FPRISC
 * (the log is programs/mods/qlog.fpr). The HAL will happily read or overwrite any
 * page directly; that the filesystem above chooses to only ever APPEND
 * is the filesystem's discipline, not the driver's.
 *
 * It is a BLOCK class driver (hal/classes/block.h): virtio_blk_ops below,
 * named in bsp/virt/board.json (tools/board.sol); the FP-RISC primitives (blkPages, blkRead,
 * blkWrite, ...) are the class's, in hal/classes/block.c.
 *
 * A page read materializes as a 4096-byte String on the FPRISC heap:
 * "streaming" is the FPRISC pattern of read page -> inspect -> drop,
 * page by page, which is why runtime.c's free-list classes now reach
 * 8 KiB (a page String + headers must be reclaimable on drop).
 *
 * Driver notes:
 *   - same virtio-mmio probe as net.c (legacy v1 + modern v2), but
 *     DeviceID 2; the two probes scan the same 8 slots and claim
 *     different devices, so net + blk coexist.
 *   - one virtqueue, one outstanding request, actor-parked timed poll for
 *     completion — the UART discipline again. A request is the standard
 *     3-descriptor chain: 16-byte header, 4 KiB data, 1 status byte.
 *   - negotiates FLUSH when offered, plus VERSION_1 on modern devices.
 *
 * Failure (2026-10-01, docs/2026-10-01-DISK-HARDENING.md): nothing here
 * halts the machine and nothing waits without a deadline.  A request the
 * device does not complete within BLK_DEADLINE, an I/O error, a missing
 * disk or an out-of-range page FAIL-STOPS the calling actor
 * (fpr_actor_fail: its RPC callers hear "dead actor").  The DMA buffers of
 * a request the device may still be working on stay reserved until the
 * used ring shows it complete or a reset is confirmed; a stalled orphan is
 * reset by the next caller once it is older than the deadline, and a
 * device that does not come back from reset takes the disk OFFLINE --
 * every later request is refused at once. */
#include "fpr.h"
#include "../blk_pack.h"
#include "../classes/block.h"
#include "blockpolicy.h"
#if __riscv_xlen == 64
#include "virtio.h"
#endif

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;

#define FENCE() __asm__ volatile("fence rw, rw" ::: "memory")
#define FENCE_IO() __asm__ volatile("fence io, io" ::: "memory")

/* ---- virtio-mmio (register map identical to net.c) -------------------- */
#define VIRTIO_SLOT0   0x10001000UL
#define VIRTIO_NSLOTS  8
#define VIRTIO_STRIDE  0x1000UL

#define R_MAGIC        0x000
#define R_VERSION      0x004
#define R_DEVICEID     0x008
#define R_DEVFEAT      0x010
#define R_DEVFEATSEL   0x014
#define R_DRVFEAT      0x020
#define R_DRVFEATSEL   0x024
#define R_GUESTPAGESZ  0x028  /* legacy */
#define R_QSEL         0x030
#define R_QNUMMAX      0x034
#define R_QNUM         0x038
#define R_QALIGN       0x03c  /* legacy */
#define R_QPFN         0x040  /* legacy */
#define R_QREADY       0x044  /* modern */
#define R_QNOTIFY      0x050
#define R_INTACK       0x064
#define R_STATUS       0x070
#define R_QDESCLO      0x080  /* modern */
#define R_QDESCHI      0x084
#define R_QAVAILLO     0x090
#define R_QAVAILHI     0x094
#define R_QUSEDLO      0x0a0
#define R_QUSEDHI      0x0a4
#define R_CONFIG       0x100

#define ST_ACK        1
#define ST_DRIVER     2
#define ST_DRIVER_OK  4
#define ST_FEAT_OK    8

/* split virtqueue, same static layout trick as net.c */
#define QSZ 8
typedef struct { u64 addr; u32 len; u16 flags; u16 next; } __attribute__((packed)) vq_desc_t;
typedef struct { u16 flags, idx, ring[QSZ], used_event; } __attribute__((packed)) vq_avail_t;
typedef struct { u32 id, len; } __attribute__((packed)) vq_uelem_t;
typedef struct { u16 flags, idx; vq_uelem_t ring[QSZ]; u16 avail_event; } __attribute__((packed)) vq_used_t;
#define D_NEXT  1
#define D_WRITE 2

/* ---- the page geometry: THE contract ---------------------------------- */
#define PAGE_SZ      4096
#define SEC_SZ       512
#define SEC_PER_PAGE (PAGE_SZ / SEC_SZ)

/* one outstanding request: header + data + status, physically static */
#define BLK_F_FLUSH (1u << 9)
#define BLK_T_FLUSH 4
#define BLK_T_IN    0   /* device -> memory (read)  */
#define BLK_T_OUT   1   /* memory -> device (write) */

/* The deadline: how long a request may take before the device counts as
 * stalled, in 10 MHz CLINT ticks (5 s); a test build shortens it.  Without
 * a usable clock (early boot) the same wait is counted in 200 us parks. */
#ifndef BLK_DEADLINE_TICKS
#define BLK_DEADLINE_TICKS 50000000ULL
#endif

enum { BLK_RANGE_MAX = 8 };
typedef struct { unsigned version, us, probes, factor; } blk_budget;

static volatile u32 *blk;   /* MMIO base, NULL until probed */
static int blk_can_flush;
static int blk_version;     /* 1 legacy, 2 modern */
static u64 blk_pages;       /* complete pages advertised by the device */

static struct {
  u8 mem[8192] __attribute__((aligned(4096)));
  u16 avail_shadow;
} q;
#define QDESC  ((volatile vq_desc_t *)(q.mem))
#define QAVAIL ((volatile vq_avail_t *)(q.mem + QSZ * 16))
#define QUSED  ((volatile vq_used_t *)(q.mem + 4096))

static struct { u32 type, reserved; u64 sector; } __attribute__((packed, aligned(16))) breq;
static u8 bdata[BLK_RANGE_MAX * PAGE_SZ] __attribute__((aligned(PAGE_SZ)));
/* Under blk_lock, bytes from this offset to the first page end are zero.
 * bdata starts in BSS. A read invalidates the bound before handing it to DMA. */
static uw first_page_dirty;
/* Known-zero interval relative to the start of the record payload. */
static uw payload_zero_start, payload_zero_end = (BLK_RANGE_MAX - 1) * PAGE_SZ;
static u8 bstatus __attribute__((aligned(16)));

/* Configuration publication is separate from DMA ownership. Only an idle
 * queue accepts replacement; no configuration operation parks or allocates
 * while holding its reservation. Readers use atomic 32-bit sequence snapshots
 * (also available on RV32). An orphan retains its submission's budget. */
static unsigned cfg_seq, cfg_deadline_us = BLK_DEADLINE_TICKS / 10,
                cfg_reset_probes = 1000, cfg_wait_factor = 3;
static unsigned active_deadline_us, active_reset_probes;
/* One atomic ownership word. Every non-idle state reserves the DMA backing;
 * offline is terminal. Only a successful policy transition grants effects. */
static unsigned blk_owner;
static u16 blk_before;
static uint64_t blk_since; /* mtime the request in flight was submitted */

#ifdef QOS_BLK_TEST
static unsigned blk_test_claim, blk_test_resets;
static unsigned blk_test_stall, blk_test_reset_fails, blk_test_hold_reset,
                blk_test_reset_pending, blk_test_reset_delay;
#endif

#ifdef QOS_REPLAY_BLK_PROFILE
void qos_replay_device_stamps(uw page, uint64_t submitted, uint64_t observed);
void qos_replay_blk_cost(uw page, uint64_t lock, uint64_t transfer, uint64_t copy);
#endif
#ifdef QOS_POLL_TRIAL
extern unsigned qos_trial_poll_us;
void qos_trial_polls(uw page, uw count, uint64_t parked);
#endif

static void bputs(const char *s);
static u32 rr(u32 off);
static void wr(u32 off, u32 v);
static blk_budget blk_budget_get(void);
static unsigned blk_state_get(void);
static int blk_change(unsigned expected, unsigned event);
static int blk_probe(void);
static int blk_init(void);
static void blk_lock(void);
static void blk_unlock(void);
static void blk_rw(u64 page, u32 bytes, u32 type);
static void stage_first_page(const u8 *src, uw len);
static void stage_payload(const u8 *src, uw len, uw capacity);

/* ---- Public device setup, BLOCK class ops, and FP-RISC surface ---- */

/* a request that cannot be made: refused, the caller fail-stops */

/* ---- device table hook + FPRISC surface -------------------------------- */
void blk_setup(void) {
  static int done;
  if (done) return;
  done = 1;
  if (!blk_probe()) bputs("[blk] no virtio-blk device found\n");
}

/* ---- the BLOCK class ops (hal/classes/block.h) --------------------------
 * hal/classes/block.c checks every argument and page range before calling
 * these; they move pages and keep the DMA and failure discipline above. */
static uint64_t vb_pages(void *st) {
  (void)st;
  return blk ? blk_pages : 0;
}

static void vb_read(void *st, uint64_t page, uint32_t count, uint8_t *dst) {
  (void)st;
#ifdef QOS_REPLAY_BLK_PROFILE
  uint64_t start = hal_mtime();
#endif
  /* DMA always targets driver storage. On timeout or caller death the
   * existing orphan/reset protocol retains this entire range buffer. */
  blk_lock();
#ifdef QOS_REPLAY_BLK_PROFILE
  uint64_t acquired = hal_mtime();
#endif
  blk_rw(page, count * PAGE_SZ, 0);
#ifdef QOS_REPLAY_BLK_PROFILE
  uint64_t transferred = hal_mtime();
#endif
  __builtin_memcpy(dst, bdata, (uw)count * PAGE_SZ);
#ifdef QOS_REPLAY_BLK_PROFILE
  uint64_t copied = hal_mtime();
#endif
  blk_unlock();
#ifdef QOS_REPLAY_BLK_PROFILE
  if (count == 1) qos_replay_blk_cost((uw)page, acquired - start, transferred - acquired, copied - transferred);
#endif
}

static void vb_write_record(void *st, uint64_t page, const uint8_t *hdr, uint32_t hlen,
                            const uint8_t *payload, uint32_t plen) {
  (void)st;
  uw pages = 1 + (plen + PAGE_SZ - 1) / PAGE_SZ;
  blk_lock();
  stage_first_page(hdr, hlen);
  stage_payload(payload, plen, (pages - 1) * PAGE_SZ);
  blk_rw(page, (u32)(pages * PAGE_SZ), 1);
  blk_unlock();
}

static int vb_flush(void *st) {
  (void)st;
#ifdef QOS_BLK_TEST_NO_FLUSH
  /* Exercise buffered owners even when QEMU offers VIRTIO_BLK_F_FLUSH. */
  return 1;
#endif
  blk_lock();
  if (!blk_can_flush) { blk_unlock(); return 1; }
  blk_rw(0, 0, BLK_T_FLUSH);
  blk_unlock();
  return 0;
}

const qos_block_ops virtio_blk_ops = {
  .version = QOS_BLOCK_OPS_VERSION, .range_max = BLK_RANGE_MAX,
  .pages = vb_pages, .read = vb_read, .write_record = vb_write_record, .flush = vb_flush,
};

/* Native-only policy mechanism. (version, deadline microseconds, reset probes,
 * waiter factor). Negative configure codes: invalid -1, busy -2, stale -3,
 * offline -4. Admission/authority and their messages live in std/block.fpr. */
static V h_blkBudgetGet(V u) {
  (void)u;
  blk_budget b = blk_budget_get();
  hdr_t *t = (hdr_t *)fpr_alloc(8 + 4 * sizeof(V));
  t->tid = T_TUP4; t->var = 0;
  V *fields = (V *)((char *)t + 8);
  fields[0] = TAG(b.version); fields[1] = TAG(b.us);
  fields[2] = TAG(b.probes); fields[3] = TAG(b.factor);
  return (V)t;
}

static V h_blkBudgetSet(V request) {
  if (ISINT(request) || TID(request) != T_TUP4) return TAG(-1);
  V *fields = (V *)((char *)request + 8);
  for (int i = 0; i < 4; i++) if (!ISINT(fields[i])) return TAG(-1);
  sw version = UNTAG(fields[0]), us = UNTAG(fields[1]), probes = UNTAG(fields[2]), factor = UNTAG(fields[3]);
#if __riscv_xlen == 64
  if (!qos_blk_budget_valid(us, probes, factor)) return TAG(-1);
#else
  if (us < 1 || us > 60000000 || probes < 1 || probes > 100000 || factor < 1 || factor > 64) return TAG(-1);
#endif
  if (blk_state_get() == BLK_OFFLINE) return TAG(-4);
  if (!blk_change(BLK_IDLE, BLK_ACQUIRE)) return TAG(blk_state_get() == BLK_OFFLINE ? -4 : -2);
  int code = 0;
  unsigned seq = __atomic_load_n(&cfg_seq, __ATOMIC_SEQ_CST);
  if (version < 0 || (uw)version != seq / 2 || seq >= 0x7ffffffcU) code = -3;
  else {
    __atomic_store_n(&cfg_seq, seq + 1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&cfg_deadline_us, (unsigned)us, __ATOMIC_SEQ_CST);
    __atomic_store_n(&cfg_reset_probes, (unsigned)probes, __ATOMIC_SEQ_CST);
    __atomic_store_n(&cfg_wait_factor, (unsigned)factor, __ATOMIC_SEQ_CST);
    __atomic_store_n(&cfg_seq, seq + 2, __ATOMIC_SEQ_CST);
    code = (seq + 2) / 2;
  }
  (void)blk_change(BLK_HELD, BLK_RELEASE);
  return TAG(code);
}

FPR_FN(fpr_g_blkBudgetGet, h_blkBudgetGet, 1);
FPR_FN(fpr_g_blkBudgetSet, h_blkBudgetSet, 1);

#ifdef QOS_BLK_TEST
static V h_blkTestClaim(V command) {
  unsigned value = (unsigned)UNTAG(command);
  if (value == 1 || value == 3)
    __atomic_store_n(&blk_test_claim, value, __ATOMIC_RELEASE);
  return TAG(__atomic_load_n(&blk_test_claim, __ATOMIC_ACQUIRE));
}
static V h_blkTestResetCount(V u) {
  (void)u; return TAG(__atomic_load_n(&blk_test_resets, __ATOMIC_ACQUIRE));
}
/* test-only (never in an ordinary build): withhold the doorbell of the
 * next request (a device that never completes it), and make the next
 * reset fail to come back */
static V h_blkTestStall(V u) { (void)u; blk_test_stall = 1; return TAG(0); }
static V h_blkTestStallNth(V n) { blk_test_stall = (unsigned)UNTAG(n); return TAG(0); }
static V h_blkTestResetFails(V u) { (void)u; blk_test_reset_fails = 1; return TAG(0); }
static V h_blkTestResetDelay(V n) { blk_test_reset_delay = (unsigned)UNTAG(n); return TAG(0); }
static V h_blkTestHoldReset(V phase) { blk_test_hold_reset = (unsigned)UNTAG(phase); return TAG(0); }
static V h_blkTestResetPending(V u) {
  (void)u; return TAG(__atomic_load_n(&blk_test_reset_pending, __ATOMIC_ACQUIRE));
}
static V h_blkTestBusy(V u) { (void)u; return TAG(blk_state_get() != BLK_IDLE); }
static V h_blkTestReserved(V u) {
  (void)u;
  return TAG(blk_state_get() == BLK_OFFLINE);
}
/* Deliver a previously suppressed notify only after its owner is gone.
 * Wait for actual device completion, leaving the orphan claim to the driver. */
static V h_blkTestCompleteOrphan(V u) {
  (void)u;
  if (blk_state_get() != BLK_ORPHAN) return TAG(0);
  wr(R_QNOTIFY, 0);
  for (unsigned i = 0; i < 5000; i++) {
    FENCE();
    if (QUSED->idx != blk_before) return TAG(1);
    fpr_actor_sleep_us(100);
  }
  return TAG(0);
}
/* the machine clock, in microseconds (10 MHz CLINT) */
static V h_blkTestNow(V u) { (void)u; return TAG((sw)(hal_mtime() / 10)); }

FPR_FN(fpr_g_blkTestClaim, h_blkTestClaim, 1);
FPR_FN(fpr_g_blkTestResetCount, h_blkTestResetCount, 1);
FPR_FN(fpr_g_blkTestStall, h_blkTestStall, 1);
FPR_FN(fpr_g_blkTestStallNth, h_blkTestStallNth, 1);
FPR_FN(fpr_g_blkTestResetFails, h_blkTestResetFails, 1);
FPR_FN(fpr_g_blkTestResetDelay, h_blkTestResetDelay, 1);
FPR_FN(fpr_g_blkTestBusy, h_blkTestBusy, 1);
FPR_FN(fpr_g_blkTestHoldReset, h_blkTestHoldReset, 1);
FPR_FN(fpr_g_blkTestResetPending, h_blkTestResetPending, 1);
FPR_FN(fpr_g_blkTestReserved, h_blkTestReserved, 1);
FPR_FN(fpr_g_blkTestCompleteOrphan, h_blkTestCompleteOrphan, 1);
FPR_FN(fpr_g_blkTestNow, h_blkTestNow, 1);
#endif

/* ---- Helpers ---- */

static void bputs(const char *s) { while (*s) hal_putc(*s++); }

static void bputdec(u64 v) {
  char b[24]; int n = 0;
  do { b[n++] = '0' + (v % 10); v /= 10; } while (v);
  while (n) hal_putc(b[--n]);
}

static u32 rr(u32 off) { FENCE_IO(); u32 v = blk[off / 4]; FENCE_IO(); return v; }
static void wr(u32 off, u32 v) { FENCE_IO(); blk[off / 4] = v; FENCE_IO(); }

static blk_budget blk_budget_get(void) {
  blk_budget b;
  unsigned end;
  do {
    b.version = __atomic_load_n(&cfg_seq, __ATOMIC_SEQ_CST);
    if (b.version & 1) continue;
    b.us = __atomic_load_n(&cfg_deadline_us, __ATOMIC_SEQ_CST);
    b.probes = __atomic_load_n(&cfg_reset_probes, __ATOMIC_SEQ_CST);
    b.factor = __atomic_load_n(&cfg_wait_factor, __ATOMIC_SEQ_CST);
    end = __atomic_load_n(&cfg_seq, __ATOMIC_SEQ_CST);
    if (end == b.version) { b.version /= 2; return b; }
  } while (1);
}

static uint64_t blk_budget_ticks(blk_budget b) { return (uint64_t)b.us * 10; }
static uint64_t blk_budget_parks(blk_budget b) { return ((uint64_t)b.us + 199) / 200; }

static unsigned blk_state_get(void) {
  return __atomic_load_n(&blk_owner, __ATOMIC_ACQUIRE);
}

static unsigned blk_next(unsigned state, unsigned event) {
#if __riscv_xlen == 64
  return (unsigned)qos_blk_ownership(state, event);
#else
  /* RV32 mechanism fallback, held to the same transition reference. */
  if (state == BLK_IDLE && event == BLK_ACQUIRE) return BLK_HELD;
  if (state == BLK_HELD && event == BLK_ABANDON) return BLK_ORPHAN;
  if (state == BLK_ORPHAN && event == BLK_RECLAIM) return BLK_RECLAIMING;
  if (state == BLK_ORPHAN && event == BLK_RESET) return BLK_RESETTING;
  if ((state == BLK_RECLAIMING || state == BLK_RESETTING) && event == BLK_FINISH) return BLK_IDLE;
  if ((state == BLK_RESETTING || state == BLK_RECLAIMING) && event == BLK_RECOVERY_FAILED) return BLK_OFFLINE;
  if (state == BLK_HELD && event == BLK_RELEASE) return BLK_IDLE;
  if ((state == BLK_RECLAIMING || state == BLK_RESETTING) && event == BLK_RETRY) return BLK_ORPHAN;
  return state <= BLK_OFFLINE ? state : BLK_OFFLINE;
#endif
}

static int blk_change(unsigned expected, unsigned event) {
  unsigned next = blk_next(expected, event);
  if (next == expected) return 0;
  return __atomic_compare_exchange_n(&blk_owner, &expected, next, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

#ifdef QOS_BLK_TEST
static void blk_test_pause_claim(void) {
  unsigned armed = 1;
  if (!__atomic_compare_exchange_n(&blk_test_claim, &armed, 2, 0,
                                   __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
  while (__atomic_load_n(&blk_test_claim, __ATOMIC_ACQUIRE) == 2)
    fpr_actor_sleep_us(100);
  __atomic_store_n(&blk_test_claim, 0, __ATOMIC_RELEASE);
}

static void blk_test_pause_reset(unsigned phase) {
  if (blk_test_hold_reset != phase) return;
  blk_test_hold_reset = 0;
  __atomic_store_n(&blk_test_reset_pending, phase, __ATOMIC_RELEASE);
  for (;;) fpr_actor_sleep_us(100);
}
#endif

static int blk_expired(uint64_t since, uint64_t parks, uint64_t ticks, uint64_t park_limit) {
  uint64_t now = hal_mtime();
#if __riscv_xlen == 64
  return qos_blk_expired(since, now, ticks, parks, park_limit);
#else
  uint64_t elapsed = (since && now) ? now - since : 0;
  return since ? elapsed >= ticks : parks >= park_limit;
#endif
}

/* a killed owner: the request stays in flight, its buffers reserved */
static void blk_abandon(void *unused) {
  (void)unused;
  (void)blk_change(BLK_HELD, BLK_ABANDON);
}

/* A recovery owner can park or be killed. Keep all DMA backing reserved by
 * atomically replacing RESETTING/RECLAIMING with OFFLINE; later callers never reuse
 * a partially rebuilt queue. Restart/reprobe is a separate administrative act. */
static void blk_recovery_abandon(void *unused) {
  (void)unused;
  unsigned state = blk_state_get();
  (void)blk_change(state, BLK_RECOVERY_FAILED);
}

static int blk_reset_step(u32 status, int attempt, int limit) {
#if __riscv_xlen == 64
  return qos_blk_reset_step(status, attempt, limit);
#else
  return attempt >= limit ? 2 : status == 0 ? 1 : 0;
#endif
}

/* Reset, CONFIRMED: after the driver writes 0 the device may not touch the
 * queue or the buffers again once it reads back 0 (virtio 1.x, 4.2.2.1).
 * Only then is the queue rebuilt and the buffers free.  1 = the device is
 * back. */
static int blk_reset(void) {
#ifdef QOS_BLK_TEST
  __atomic_fetch_add(&blk_test_resets, 1, __ATOMIC_RELAXED);
#endif
  wr(R_STATUS, 0);
#ifdef QOS_BLK_TEST
  blk_test_pause_reset(2);
#endif
  int confirmed = 0;
  int limit = __atomic_load_n(&active_reset_probes, __ATOMIC_ACQUIRE);
  for (int i = 0;; i++) {
    /* Exhaustion is decided before another MMIO probe. */
    if (blk_reset_step(1, i, limit) == 2) break;
    u32 status = rr(R_STATUS);
#ifdef QOS_BLK_TEST
    if ((unsigned)i < blk_test_reset_delay) status = 1;
#endif
    int step = blk_reset_step(status, i, limit);
    if (step == 1) { confirmed = 1; break; }
    if (step == 2) break;
    fpr_actor_sleep_us(100);
  }
#ifdef QOS_BLK_TEST
  blk_test_reset_delay = 0;
  if (blk_test_reset_fails) { blk_test_reset_fails = 0; confirmed = 0; }
#endif
  if (!confirmed) return 0;
  return blk_init();
}

static int blk_orphan_expired(uint64_t parks) {
  blk_budget budget = {.us = __atomic_load_n(&active_deadline_us, __ATOMIC_ACQUIRE)};
  return blk_expired(blk_since, parks, blk_budget_ticks(budget), blk_budget_parks(budget));
}

/* The observation that selected a claim can be stale (an orphan-state ABA).
 * Revalidate DMA facts under exclusive ownership before effects or release. */
static int blk_claim_step(unsigned state, uint64_t parks) {
  FENCE();
  int completed = QUSED->idx != blk_before;
  int reset_due = !completed && blk_orphan_expired(parks);
#if __riscv_xlen == 64
  return qos_blk_claim_step(state, completed, reset_due);
#else
  return state == BLK_RECLAIMING ? (completed ? 1 : 0) :
         state == BLK_RESETTING && !completed && reset_due ? 2 : 0;
#endif
}

static void blk_lock(void) {
  uint64_t t0 = 0, wait_ticks = 0, wait_parks = 0, parks = 0;
  int waiting = 0;
  while (!blk_change(BLK_IDLE, BLK_ACQUIRE)) {
    /* A killed or timed-out owner cannot release DMA storage before the
     * device is done with it: completion, or a confirmed reset. */
    unsigned state = blk_state_get();
    if (state == BLK_OFFLINE)
      fpr_actor_fail("blk: the disk is offline (recovery did not finish) -- request refused");
    if (!waiting) {
      t0 = hal_mtime();
      blk_budget budget = blk_budget_get();
      wait_ticks = budget.factor * blk_budget_ticks(budget);
      wait_parks = budget.factor * blk_budget_parks(budget);
      waiting = 1;
    }
    FENCE();
    int completed = state == BLK_ORPHAN && QUSED->idx != blk_before;
    int reset_due = state == BLK_ORPHAN && !completed && blk_orphan_expired(parks);
    int wait_due = state != BLK_ORPHAN && blk_expired(t0, parks, wait_ticks, wait_parks);
#if __riscv_xlen == 64
    int action = qos_blk_waiting(state, completed, reset_due, wait_due);
#else
    int action = state == BLK_ORPHAN ? (completed ? 1 : reset_due ? 2 : 0) : (wait_due ? 3 : 0);
#endif
    if (action == 1 || action == 2) {
#ifdef QOS_BLK_TEST
      blk_test_pause_claim();
#endif
      if (action == 1) {
        if (blk_change(BLK_ORPHAN, BLK_RECLAIM)) {
          if (blk_claim_step(BLK_RECLAIMING, parks) != 1) {
            (void)blk_change(BLK_RECLAIMING, BLK_RETRY);
            continue;
          }
          if (!fpr_actor_cleanup_set(blk_recovery_abandon, &blk_owner)) {
            blk_recovery_abandon(0);
            fpr_actor_fail("blk: could not own reclaim cleanup -- disk offline");
          }
#ifdef QOS_BLK_TEST
          blk_test_pause_reset(3);
#endif
          wr(R_INTACK, 3);
          fpr_actor_cleanup_clear(&blk_owner);
          (void)blk_change(BLK_RECLAIMING, BLK_FINISH);
        }
      } else if (blk_change(BLK_ORPHAN, BLK_RESET)) {
        if (blk_claim_step(BLK_RESETTING, parks) != 2) {
          (void)blk_change(BLK_RESETTING, BLK_RETRY);
          continue;
        }
        /* the orphan is past the deadline: the device stalled */
        if (!fpr_actor_cleanup_set(blk_recovery_abandon, &blk_owner)) {
          blk_recovery_abandon(0);
          fpr_actor_fail("blk: could not own reset cleanup -- disk offline");
        }
#ifdef QOS_BLK_TEST
        blk_test_pause_reset(1);
#endif
        int recovered = blk_reset();
        fpr_actor_cleanup_clear(&blk_owner);
        if (recovered) {
          bputs("[blk] the device stalled on an abandoned request; reset, that request was dropped\n");
          (void)blk_change(BLK_RESETTING, BLK_FINISH);
        } else {
          /* still possibly DMA-ing: the buffers stay reserved for good */
          bputs("[blk] the device stalled and did not come back from reset: disk offline\n");
          (void)blk_change(BLK_RESETTING, BLK_RECOVERY_FAILED);
          fpr_actor_fail("blk: the device stalled and did not come back from reset -- disk offline");
        }
        continue;
      }
    } else if (action == 3) {
      /* a live owner has its own deadline, after which the buffers become
       * an orphan's; waiting three deadlines means something is wrong */
      fpr_actor_fail("blk: exhausted the configured waiting budget for the disk -- request refused");
    }
    parks++;
    fpr_actor_sleep_us(200);
  }
  blk_budget acquired = blk_budget_get();
  __atomic_store_n(&active_deadline_us, acquired.us, __ATOMIC_RELEASE);
  __atomic_store_n(&active_reset_probes, acquired.probes, __ATOMIC_RELEASE);
  fpr_actor_cleanup_set(blk_abandon, &blk_owner);
}

static void blk_unlock(void) {
  fpr_actor_cleanup_clear(&blk_owner);
  (void)blk_change(BLK_HELD, BLK_RELEASE);
}

static void vq_setup(void) {
  for (u32 i = 0; i < sizeof(q.mem); i++) q.mem[i] = 0;
  q.avail_shadow = 0;
  /* Every available slot names head zero. Queue reset cleared the ring. */
  volatile vq_desc_t *desc = QDESC;
  desc[0].addr = (u64)(uintptr_t)&breq;
  desc[0].len = sizeof breq;
  desc[0].flags = D_NEXT;
  desc[1].addr = (u64)(uintptr_t)bdata;
  desc[1].next = 2;
  desc[2].addr = (u64)(uintptr_t)&bstatus;
  desc[2].len = 1;
  desc[2].flags = D_WRITE;
#if __riscv_xlen == 64
  if (!qos_virtio_queue(blk, 0, QSZ, q.mem)) fpr_cpanic("blk: queue too small");
#else
  wr(R_QSEL, 0);
  if (rr(R_QNUMMAX) < QSZ) fpr_cpanic("blk: queue too small");
  wr(R_QNUM, QSZ);
  if (blk_version == 1) {
    wr(R_QALIGN, 4096);
    wr(R_QPFN, (u32)(((u64)(uintptr_t)q.mem) >> 12));
  } else {
    u64 d = (u64)(uintptr_t)QDESC, a = (u64)(uintptr_t)QAVAIL, u = (u64)(uintptr_t)QUSED;
    wr(R_QDESCLO, (u32)d);  wr(R_QDESCHI, (u32)(d >> 32));
    wr(R_QAVAILLO, (u32)a); wr(R_QAVAILHI, (u32)(a >> 32));
    wr(R_QUSEDLO, (u32)u);  wr(R_QUSEDHI, (u32)(u >> 32));
    wr(R_QREADY, 1);
  }
#endif
}

/* bring a reset device up: status handshake, features, the queue, DRIVER_OK
 * (boot, and recovery after a stalled request).  0 = the device refused */
static int blk_init(void) {
#if __riscv_xlen == 64
  if (!qos_virtio_negotiate(blk, BLK_F_FLUSH)) return 0;
  wr(R_DEVFEATSEL, 0);
  blk_can_flush = (rr(R_DEVFEAT) & BLK_F_FLUSH) != 0;
  vq_setup();
  qos_virtio_ready(blk);
  return 1;
#else
  wr(R_STATUS, ST_ACK);
  wr(R_STATUS, ST_ACK | ST_DRIVER);
  wr(R_DEVFEATSEL, 0);
  u32 low = rr(R_DEVFEAT) & BLK_F_FLUSH;
  blk_can_flush = low != 0;
  wr(R_DRVFEATSEL, 0);
  wr(R_DRVFEAT, low);
  if (blk_version == 2) {
    wr(R_DEVFEATSEL, 1);
    u32 feat1 = rr(R_DEVFEAT);
    wr(R_DRVFEATSEL, 1);
    wr(R_DRVFEAT, feat1 & 1u);              /* VIRTIO_F_VERSION_1 */
    wr(R_STATUS, ST_ACK | ST_DRIVER | ST_FEAT_OK);
    if (!(rr(R_STATUS) & ST_FEAT_OK)) return 0;
  } else {
    wr(R_GUESTPAGESZ, 4096);
  }
  vq_setup();
  wr(R_STATUS, ST_ACK | ST_DRIVER | (blk_version == 2 ? ST_FEAT_OK : 0) | ST_DRIVER_OK);
  return 1;
#endif
}

static u64 blk_probe_pages(void) {
  u64 sectors = 0;
  for (int byte = 7; byte >= 0; byte--)
    sectors = (sectors << 8) | ((volatile u8 *)blk)[R_CONFIG + byte];
  return sectors / SEC_PER_PAGE;
}

#if __riscv_xlen == 64
static int blk_probe(void) {
  blk = qos_virtio_probe(2);
  if (!blk) return 0;
  blk_version = rr(R_VERSION);
  wr(R_STATUS, 0);
  if (!blk_init()) fpr_cpanic("blk: FEATURES_OK refused");
  blk_pages = blk_probe_pages();
  bputs("[blk] virtio-blk v"); hal_putc('0' + blk_version);
  bputs(" slot "); hal_putc('0' + ((uintptr_t)blk - VIRTIO_SLOT0) / VIRTIO_STRIDE);
  bputs(", "); bputdec(blk_pages); bputs(" pages of 4096 bytes\n");
  return 1;
}
#else
static int blk_probe(void) {
  for (int i = 0; i < VIRTIO_NSLOTS; i++) {
    blk = (volatile u32 *)(VIRTIO_SLOT0 + i * VIRTIO_STRIDE);
    if (rr(R_MAGIC) != 0x74726976) continue;
    if (rr(R_DEVICEID) != 2) continue;      /* 2 = virtio-blk */
    blk_version = rr(R_VERSION);
    if (blk_version != 1 && blk_version != 2) continue;

    wr(R_STATUS, 0);                        /* reset */
    if (!blk_init()) fpr_cpanic("blk: FEATURES_OK refused");

    /* capacity: u64 sector count at config+0, byte reads for alignment */
    blk_pages = blk_probe_pages();

    bputs("[blk] virtio-blk v");
    hal_putc('0' + blk_version);
    bputs(" slot ");
    hal_putc('0' + i);
    bputs(", ");
    bputdec(blk_pages);
    bputs(" pages of 4096 bytes\n");
    return 1;
  }
  blk = 0;
  return 0;
}
#endif

/* One contiguous transfer through the 3-descriptor chain; the caller holds the
 * lock.  On return the transfer is complete and the status good; every
 * other outcome fail-stops the caller. */
static void blk_rw(u64 page, u32 bytes, u32 type) {
  int is_write = type != BLK_T_IN;
  breq.type = type;
  breq.sector = page * SEC_PER_PAGE;
  bstatus = 0xff;

  volatile vq_desc_t *d = QDESC;
  d[0].next = type == BLK_T_FLUSH ? 2 : 1;
  if (!is_write && bytes) {
    first_page_dirty = PAGE_SZ;
    if (bytes > PAGE_SZ && bytes - PAGE_SZ > payload_zero_start)
      payload_zero_start = bytes - PAGE_SZ;
  }
  if (type != BLK_T_FLUSH) {
    d[1].len = bytes;
    d[1].flags = (u16)(D_NEXT | (is_write ? 0 : D_WRITE));
  }

  volatile vq_avail_t *av = QAVAIL;
  u16 before = QUSED->idx;
  blk_before = before;
  FENCE();
  av->idx = ++q.avail_shadow;
  FENCE();
  uint64_t start = hal_mtime();
  blk_since = start;
#ifdef QOS_REPLAY_BLK_PROFILE
  uint64_t submitted = hal_mtime();
#endif
#ifdef QOS_BLK_TEST
  if (!blk_test_stall || --blk_test_stall)
#endif
  wr(R_QNOTIFY, 0);
#if defined(QOS_POLL_TRIAL) && defined(QOS_REPLAY_BLK_PROFILE)
  uint64_t parked = 0;
  uw empty = 0;
#endif
  FENCE();
  if (QUSED->idx == before) {
    /* A pending request retains its deadline until it releases ownership. */
    blk_budget budget = {.us = __atomic_load_n(&active_deadline_us, __ATOMIC_ACQUIRE)};
    uint64_t ticks = blk_budget_ticks(budget), park_limit = blk_budget_parks(budget);
    uint64_t parks = 0;
#ifndef QOS_POLL_TRIAL
    /* Brief 10 us spin when CLINT clock is active catches fast virtio-blk
     * completions without a 200 us park; then ramp 10 -> 25 -> 50 -> 100 -> 200 us. */
    if (start) {
      while (hal_mtime() - start < 100ULL) {
        FENCE();
        if (QUSED->idx != before) goto completed_io;
      }
    }
    uw sleep_us = start ? 10 : 200;
#endif
    do {
      if (blk_expired(start, start ? parks : ++parks, ticks, park_limit)) {
        /* the device may still DMA into the buffers: they stay reserved (an
         * orphan) until it completes or a later caller resets it */
        fpr_actor_cleanup_clear(&blk_owner);
        (void)blk_change(BLK_HELD, BLK_ABANDON);
        fpr_actor_fail("blk: request timed out (the device stalled); its buffers stay reserved until it completes or is reset");
      }
#ifdef QOS_POLL_TRIAL
#ifdef QOS_REPLAY_BLK_PROFILE
      uint64_t park_start = hal_mtime();
#endif
      fpr_actor_sleep_us(is_write ? 200 : qos_trial_poll_us);
#ifdef QOS_REPLAY_BLK_PROFILE
      parked += hal_mtime() - park_start;
      ++empty;
#endif
#else
      fpr_actor_sleep_us(sleep_us);
      if (start && sleep_us < 200) sleep_us = blk_next_sleep_us(sleep_us);
#endif
      FENCE();
    } while (QUSED->idx == before);
  }
#ifndef QOS_POLL_TRIAL
completed_io:
#endif
#ifdef QOS_REPLAY_BLK_PROFILE
  if (!is_write) qos_replay_device_stamps(page, submitted, hal_mtime());
#endif
#if defined(QOS_POLL_TRIAL) && defined(QOS_REPLAY_BLK_PROFILE)
  if (!is_write) qos_trial_polls(page, empty, parked);
#endif
  wr(R_INTACK, 3);
  FENCE();
  if (bstatus != 0) {
    blk_unlock();
    fpr_actor_fail("blk: device reported an I/O error");
  }
  /* Modern used.len covers the device-writable data and the status byte.
   * A short successful read must never expose the previous transfer's tail.
   * Legacy devices do not reliably report used.len. */
  volatile vq_uelem_t *completed = &QUSED->ring[before % QSZ];
  if (completed->id != 0 || (blk_version >= 2 &&
      ((!is_write && completed->len != bytes + 1) || (type == BLK_T_FLUSH && completed->len != 1)))) {
    blk_unlock();
    fpr_actor_fail("blk: incomplete or invalid device completion");
  }
}

/* The transfer may cover a partial final page; pad only the unused suffix. */
static void stage_first_page(const u8 *src, uw len) {
  __builtin_memcpy(bdata, src, len);
  if (len < first_page_dirty) __builtin_memset(bdata + len, 0, first_page_dirty - len);
  first_page_dirty = len;
}

static void stage_payload(const u8 *src, uw len, uw capacity) {
  if (!capacity) return;
  u8 *dst = bdata + PAGE_SZ;
  __builtin_memcpy(dst, src, len);
  if (len < capacity) {
    if (payload_zero_start >= payload_zero_end || capacity <= payload_zero_start ||
        len >= payload_zero_end) {
      __builtin_memset(dst + len, 0, capacity - len);
    } else {
      if (len < payload_zero_start)
        __builtin_memset(dst + len, 0, payload_zero_start - len);
      if (capacity > payload_zero_end)
        __builtin_memset(dst + payload_zero_end, 0, capacity - payload_zero_end);
    }
  }
  if (capacity < payload_zero_start || capacity > payload_zero_end)
    payload_zero_end = capacity;
  payload_zero_start = len;
}
