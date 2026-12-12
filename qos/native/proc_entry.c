/* Intent: Native QOS process entry point (`fpr_process_entry`) compiled into
 * loadable `.qa` process images in place of `crt0.S`. Supports the shared-plane
 * boot path (spawning `proc_root` as a pid-tagged ACB on the kernel's scheduler
 * after checking plane ABI versions) and the legacy single-hart nested path
 * (saving/restoring caller `tp`). Exports `qos_process_net_owner` and `Sys.caps`,
 * `Sys.storeReq`, and `Sys.ns`. Paired with `loader/process.c`. */

#include "fpr.h"
#define QOS_STORE_ABI_RUNTIME
#include "../store_abi.h"
#include "shared_boot.h"

typedef qos_shared_boot_t fpr_shared_boot_t;

#define QOS_STORE_SCRATCH (64u * 1024)

extern V fpr_fn_main(void);
extern V fpr_prim_fn_str(V v);

static const unsigned char *g_caps_bytes;
static uw g_caps_len;
static sw (*g_syscall)(uw, const char *, uw, char *, uw);
static V (*g_net_owner)(void);
static V g_reply;
static V g_ns;
static void (*g_on_exit)(void);

static V proc_root(V self);

/* ---- Process entry point (ENTRY(fpr_process_entry) in link-app.ld) ------- */

V fpr_process_entry(void *heap_base, uw heap_size, fpr_grant_t (*grow)(uw want_bytes),
                    const unsigned char *caps, uw caps_len,
                    sw (*syscall_fn)(uw, const char *, uw, char *, uw),
                    void *shared_boot) {
  extern char _bss_start[], _bss_end[];
  fpr_hart_t *caller_h;
  __asm__ volatile("mv %0, tp" : "=r"(caller_h));
  fpr_shared_boot_t *sb = (fpr_shared_boot_t *)shared_boot;
  for (char *p = _bss_start; p < _bss_end; p++) *p = 0;

  if (sb) {
    /* Shared plane: spawn root actor into kernel's queues under our pid. */
    g_caps_bytes = caps;
    g_caps_len = caps_len;
    g_syscall = syscall_fn;
    g_reply = (V)sb->reply;
    g_on_exit = sb->on_exit;
    g_ns = (V)sb->ns;
    g_net_owner = sb->net_abi == QOS_NET_BOOT_ABI ? sb->net_owner : 0;
    sb->refused = 0;
    if (!sb->actors || sb->actors->abi != FPR_PLANE_ACTORS_ABI)
      sb->refused = "plane actors ABI mismatch: rebuild the process with sol tools/build-process-app.sol";
    else if (!sb->memory || sb->memory->abi != FPR_PLANE_MEMORY_ABI)
      sb->refused = "plane memory ABI mismatch: rebuild the process with sol tools/build-process-app.sol";
    if (sb->refused) { sb->root = 0; return V_UNIT; }
    fpr_plane_actors = sb->actors;
    fpr_plane_memory = sb->memory;
#ifdef FPR_COMPACT_CELLS
    if (fpr_layout_register(0)) {
      sb->refused = "constructor layout metadata rejected";
      sb->root = 0; return V_UNIT;
    }
#endif
    {
      extern char _proc_image_start[], _proc_image_end[];
      fpr_static_lo = _proc_image_start;
      fpr_static_hi = _proc_image_end;
    }
    (void)heap_base; (void)heap_size; (void)grow;
    /* Preheadered heap PAP so spawn's deep copier reads a valid allocation size. */
    pap0_t *root = (pap0_t *)fpr_alloc(sizeof(pap0_t) + sizeof(V));
    root->tid = T_PAP;
    root->var = 0;
    root->fn = (uw)proc_root;
    root->arity = 1;
    root->nargs = 0;
    *(V *)((char *)root + sizeof(pap0_t)) = 0;
    sb->root = (void *)fpr_plane_actors->spawn_pid((V)root, sb->pid);
    return V_UNIT;
  }

  /* Legacy single-hart nested scheduler path (restores caller's tp on exit). */
  fpr_hart_t *h = &fpr_harts[0];
  h->id = 0;
  fpr_pool_init(&h->pool, 0);
  {
    fpr_slab_t *sl = (fpr_slab_t *)heap_base;
    sl->next = 0;
    sl->owner = &h->pool;
    sl->escaped = 0;
    sl->holds = 0;
    sl->hp = fpr_slab_start(sl);
    sl->end = (char *)heap_base + heap_size;
    h->pool.cur = sl;
    h->pool.buckets = (void **)sl->hp;
    sl->hp += FPR_NBUCKETS * sizeof(void *);
    for (int i = 0; i < FPR_NBUCKETS; i++) h->pool.buckets[i] = 0;
  }
  h->current = 0;
  h->rq_head = h->rq_tail = 0;
  __atomic_store_n(&h->idle, 0, __ATOMIC_RELAXED);
  h->fuel_preempts = 0;
  h->rpos = 0;
  fpr_set_tp(h);

  g_caps_bytes = caps;
  g_caps_len = caps_len;
  g_syscall = syscall_fn;
  fpr_grow_memory = grow;
  fpr_is_process = 1;
  fpr_process_done = 0;

#ifdef FPR_COMPACT_CELLS
  if (fpr_layout_register(0)) fpr_cpanic("constructor layout metadata rejected");
#endif
  fpr_actors_init();
  fpr_hart_main(0);
  V result = fpr_process_result_get();
  fpr_set_tp(caller_h); /* restore physical tp register before returning */
  return result;
}

V qos_process_net_owner(void) { return g_net_owner ? g_net_owner() : TAG(0); }

/* ---- Sys.* FP-RISC primitives -------------------------------------------- */

static V h_sys_caps(V d) {
  (void)d;
  return (V)fpr_mkstr(g_caps_bytes ? g_caps_bytes : (const unsigned char *)"", g_caps_len);
}
FPR_FN(fpr_g_Sys_x2ecaps, h_sys_caps, 1);

static V h_sys_ns(V d) { (void)d; return g_ns ? g_ns : TAG(0); }
FPR_FN(fpr_g_Sys_x2ens, h_sys_ns, 1);

static V h_sys_store_req(V tagv, V payv) {
  if (!ISINT(tagv)) fpr_cpanic("Sys.storeReq: tag must be an Int");
  if (ISINT(payv) || TID(payv) != T_STR) fpr_cpanic("Sys.storeReq: payload must be a String");
  if (!g_syscall) return fpr_mkresult(1, "no syscall channel (standalone run)");
  str_t *s = (str_t *)payv;
  str_t *big;
  char *out = (char *)fpr_alloc_raw((V)QOS_STORE_SCRATCH); /* per-call buffer */
  sw r = qos_store_call_grow(g_syscall, (uw)UNTAG(tagv), (const char *)s->bytes, s->len,
                             out, QOS_STORE_SCRATCH, &big);
  const char *why = big ? (const char *)big->bytes : out;
  V res = r >= 0 ? (big ? qos_store_ok_str(big) : fpr_mkresultn(0, out, (uw)r))
        : r == -2 ? fpr_mkresult(1, "no disk")
        : r == -3 ? fpr_mkresult(1, "storage: unknown request tag")
        : fpr_mkresult(1, why[0] ? why : "storage error");
  if (big && r < 0) fpr_free((V)big);
  fpr_free_raw((V)out);
  return res;
}
FPR_FN(fpr_g_Sys_x2estoreReq, h_sys_store_req, 2);

/* ---- Helpers ---- */

/* Root ACB body: run main, deliver rendered string as Ok T_RESULT to launcher. */
static V proc_root(V self) {
  V r = fpr_prim_fn_str(fpr_fn_main());
  /* Force a preheadered heap copy so send's deep copier never reads rodata. */
  str_t *rs = (str_t *)r;
  r = (V)fpr_mkstr(rs->bytes, rs->len);
  hdr_t *res = (hdr_t *)fpr_alloc(8 + sizeof(uw));
  res->tid = T_RESULT;
  res->var = 0; /* Ok */
  *(V *)((char *)res + 8) = r;
  for (int t = 0; !fpr_sent(fpr_send_as((uw)self, g_reply, (V)res)); t++) {
    if (t >= 3) {
      static const char why[] = "process: the launcher's mailbox refused the result; the root ends unanswered";
      fpr_logput(2, why, sizeof why - 1);
      break;
    }
    fpr_actor_sleep_us(1000);
  }
  if (g_on_exit) g_on_exit();
  return V_UNIT;
}
