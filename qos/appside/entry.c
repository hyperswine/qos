/* Intent: Freestanding app-side entry point (`qos_app_entry`) and system
 * primitives (`Sys.caps`, `Sys.storeReq`, `Sys.compile`, `Sys.attachImage`,
 * `Sys.images`, `Sys.shutdown*`, `Sys.ready`) for QOS Portable apps.
 * Initializes the app's own buddy over the host-handed arena (ABI v12),
 * wires the HAL table, log sink, panic persistence, and multi-hart threads,
 * then runs actor 0 and renders its result into the host's output buffer.
 * Device/HAL dispatch lives in `qos/appside/hal.c`. */

#include "fpr.h"
#include "qos_abi.h"
#define QOS_STORE_ABI_RUNTIME
#include "../store_abi.h"

#if defined(FPR_QOSAPP_SINGLE)
fpr_hart_t *fpr_posix_hart;
#elif !defined(__aarch64__)
uw fpr_g_tlsoff; /* x64 only: %fs TLS borrow displacement (fpr.h) */
#endif

const qos_hal_t *qos_hal; /* installed before anything can call out */

int fpr_mod_attach(const uw *tab);
void fpr_mod_detach(const uw *tab);
extern const uw qos_exports[];
void qosp_sha256_pair(const unsigned char *, uint64_t, const unsigned char *, uint64_t, unsigned char[32]);

#define QOS_STORE_SCRATCH (64u * 1024)

typedef struct {
  fpr_image_t im;
  uint64_t base, execsz; /* pages the host made r-x: restored to r-w before reuse */
  int ending;
  const uw *modtab;      /* module table in registry: detached before free */
} plug_image_t;

static int g_shutdown_finished;
static int g_shutdown_status;
static const unsigned char *g_caps_bytes;
static uw g_caps_len;
static int64_t (*g_syscall)(uint64_t, const char *, uint64_t, char *, uint64_t);
static fpr_lock_t g_plug_lock;

static void qos_hart_thread(uint64_t i);
static void qos_host_ring_sink(const char *line, uint64_t n);
static void qos_panic_persist(const char *msg, uw n);
static void plug_image_quiet(uw pid);
static qos_span_t span_of(V v, const char *who);
static qos_span_t list_str(V l, uw n, const char *who);
static const char *complete_imports(unsigned char *base, uw memsz, qos_span_t imp,
                                    char *err, uw errcap);
static int digest_is(qos_span_t want, const unsigned char *a, uw an, const unsigned char *b, uw bn);

/* ---- App entry point (ENTRY(qos_app_entry) in link-qosapp.ld) ------------ */

int64_t qos_app_entry(const qos_boot_t *boot, char *result_out,
                      uw result_cap) {
  extern char _bss_start[], _bss_end[];
  for (char *p = _bss_start; p < _bss_end; p++) *p = 0;

  if (!boot || boot->abi_version != QOS_ABI_VERSION) return -1;
  qos_hal = boot->hal; /* first: panics from here on can reach putc */
  if (!qos_hal || qos_hal->version != QOS_ABI_VERSION) return -1;
  qos_hal->set_stack_query((void *(*)(uint64_t *, uint64_t *))fpr_current_stack);
#if !defined(FPR_QOSAPP_SINGLE) && !defined(__aarch64__)
  fpr_g_tlsoff = boot->tls_off; /* before any tp read */
#endif

  fpr_hart_t *h = &fpr_harts[0];
  h->id = 0;
  /* Arena is ours (ABI v12): run buddy over [arena_base, arena_base + arena_size). */
  {
    uw minb = 64u * 1024;
    uw lo = ((uw)boot->arena_base + (minb - 1)) & ~(minb - 1);
    uw hi = (uw)boot->arena_base + boot->arena_size;
    if (!boot->arena_size || hi <= lo + 4 * minb) return -1;
    buddy_init((void *)lo, hi - lo);
    fpr_heap_lo = (char *)boot->arena_base;
    fpr_heap_hi = (char *)hi;
    fpr_mem_own = 1;
  }
  {
    static void *boot_bkts[FPR_NBUCKETS]; /* hart 0 lives forever */
    fpr_pool_init(&h->pool, boot_bkts);
  }
  {
    fpr_slab_t *sl = (fpr_slab_t *)fpr_mem_take_direct(256u * 1024);
    if (!sl) return -1;
    sl->next = 0;
    sl->owner = &h->pool;
    sl->escaped = 0;
    sl->holds = 0;
    sl->hp = fpr_slab_start(sl);
    sl->end = (char *)sl + buddy_block_usable_size(sl);
    h->pool.cur = sl;
  }
  h->current = 0;
  h->rq_head = h->rq_tail = 0;
  __atomic_store_n(&h->idle, 0, __ATOMIC_RELAXED);
  h->fuel_preempts = 0;
  h->rpos = 0;
  fpr_set_tp(h);

  /* Unified log plane (ABI v4): replay pending host boot lines into sev-3 ring. */
  if (qos_hal->set_log_sink) qos_hal->set_log_sink(qos_host_ring_sink);

  g_caps_bytes = boot->caps;
  g_caps_len = boot->caps_len;
  g_syscall = boot->syscall_fn;
  fpr_panic_persist = qos_panic_persist;
  fpr_grow_memory = 0; /* v12: no host grants */
  fpr_is_process = 1;
  fpr_process_done = 0;

  /* Multi-hart (ABI v2): clamp host's desired count to compile-time cap. */
  uw live = qos_hal->nharts ? qos_hal->nharts : 1;
  if (live > FPR_NHARTS) live = FPR_NHARTS;
  if (!qos_hal->start_hart) live = 1;
  fpr_live_harts = live;
  for (uw i = 1; i < live; i++) {
    fpr_hart_t *hi = &fpr_harts[i];
    hi->id = i;
    hi->fuel = 0;
  }

#ifdef FPR_COMPACT_CELLS
  if (fpr_layout_register(0)) fpr_cpanic("constructor layout metadata rejected");
#endif
  fpr_actors_init(); /* actor 0 (main) onto hart 0 */
  for (uw i = 1; i < live; i++)
    if (qos_hal->start_hart(i, qos_hart_thread))
      fpr_cpanic("boot: start_hart failed");
  fpr_hart_main(0);

  if (__atomic_load_n(&g_shutdown_finished, __ATOMIC_ACQUIRE)) {
    const char *text = __atomic_load_n(&g_shutdown_status, __ATOMIC_ACQUIRE) ? "shutdown failed" : "shutdown complete";
    uw n = 0;
    while (text[n] && n + 1 < result_cap) { result_out[n] = text[n]; n++; }
    if (result_cap) result_out[n] = 0;
    return 0;
  }
  V result = fpr_process_result_get();
  V s = fpr_prim_fn_str(result);
  str_t *st = (str_t *)s;
  uw n = st->len < result_cap - 1 ? st->len : result_cap - 1;
  for (uw i = 0; i < n; i++) result_out[i] = (char)st->bytes[i];
  result_out[n] = 0;
  return 0;
}

/* Strong Sys.sleepUs backend: rides syscall channel tag 6. */
int fpr_hal_sleep_us(uintptr_t us) {
  if (!g_syscall) return 0;
  char buf[24];
  int n = 0;
  if (us == 0) return 1;
  {
    char tmp[24];
    int i = 0;
    uintptr_t v = us;
    while (v) { tmp[i++] = (char)('0' + (v % 10)); v /= 10; }
    while (i) buf[n++] = tmp[--i];
  }
  g_syscall(6, buf, (uint64_t)n, 0, 0);
  return 1;
}

/* ---- Sys.* FP-RISC primitives -------------------------------------------- */

static V h_shutdown_requested(V u) {
  fpr_confined_refuse("Sys.shutdownRequested (the system's lifecycle)");
  (void)u;
  return TAG(qos_hal->shutdown_requested ? qos_hal->shutdown_requested() : 0);
}
static V h_shutdown_begin(V u) {
  fpr_confined_refuse("Sys.shutdownBegin (the system's lifecycle)");
  (void)u;
  if (qos_hal->shutdown_begin) qos_hal->shutdown_begin();
  return V_UNIT;
}
static V h_shutdown_complete(V status) {
  fpr_confined_refuse("Sys.shutdownComplete (the system's lifecycle)");
  if (!ISINT(status)) fpr_cpanic("Sys.shutdownComplete: status must be an Int");
  int code = UNTAG(status) == 0 ? 0 : 1;
  __atomic_fetch_or(&g_shutdown_status, code, __ATOMIC_RELAXED);
  __atomic_store_n(&g_shutdown_finished, 1, __ATOMIC_RELEASE);
  if (qos_hal->shutdown_complete) qos_hal->shutdown_complete(code);
  __atomic_store_n(&fpr_process_done, 1, __ATOMIC_RELEASE);
  fpr_fuel_exhausted(); /* fpr_process_done makes the scheduler return */
  return V_UNIT;
}
static V h_ready(V u) {
  fpr_confined_refuse("Sys.ready (the system's lifecycle)");
  (void)u;
  if (qos_hal->ready && qos_hal->ready() < 0)
    fpr_actor_fail("Sys.ready: could not publish readiness");
  return V_UNIT;
}
FPR_FN(fpr_g_Sys_x2eshutdownRequested, h_shutdown_requested, 1);
FPR_FN(fpr_g_Sys_x2eshutdownBegin, h_shutdown_begin, 1);
FPR_FN(fpr_g_Sys_x2eshutdownComplete, h_shutdown_complete, 1);
FPR_FN(fpr_g_Sys_x2eready, h_ready, 1);

static V h_sys_caps(V d) {
  (void)d;
  return (V)fpr_mkstr(g_caps_bytes ? g_caps_bytes : (const unsigned char *)"",
                      g_caps_len);
}
FPR_FN(fpr_g_Sys_x2ecaps, h_sys_caps, 1);

static V h_sys_images(V d) { (void)d; return TAG((sw)fpr_image_count()); }
FPR_FN(fpr_g_Sys_x2eimages, h_sys_images, 1);

/* Sys.attachImage <id> <abi> <sha> <relsha> <nums> [IMAGE, RELOC, IMPORT] -> Ok "" | Err reason */
static V h_sys_attach_image(V idv, V abiv, V shav, V relshav, V numsv, V secsv) {
  fpr_confined_refuse("Sys.attachImage (loading code)");
  if (!g_syscall) return fpr_mkresult(1, "no syscall channel (standalone run)");
  uw n[5];
  if (!fpr_list_ints(numsv, n, 5)) fpr_cpanic("Sys.attachImage: nums must be [base, entry, execsz, rwoff, memsz]");
  qos_span_t img = list_str(secsv, 0, "Sys.attachImage: sections must be [IMAGE, RELOC, IMPORT]");
  qos_span_t rel = list_str(secsv, 1, "Sys.attachImage: sections must be [IMAGE, RELOC, IMPORT]");
  qos_span_t imp = list_str(secsv, 2, "Sys.attachImage: sections must be [IMAGE, RELOC, IMPORT]");
  if (n[0] != 0)
    return fpr_mkresult(1, "not a relocatable plugin (linked for a fixed slot): rebuild it");
  if (!digest_is(span_of(shav, "Sys.attachImage: sha must be a String"), img.p, img.n, 0, 0))
    return fpr_mkresult(1, "IMAGE sha256 mismatch (corrupt archive)");
  if (!digest_is(span_of(relshav, "Sys.attachImage: relsha must be a String"), rel.p, rel.n, imp.p, imp.n))
    return fpr_mkresult(1, "RELOC sha256 mismatch (corrupt archive)");
  uw memsz = n[4];
  const uw align = 64u * 1024;
  void *blk = buddy_alloc(sizeof(plug_image_t) + align + memsz);
  if (!blk) return fpr_mkresult(1, "no memory for the plugin");
  unsigned char *base = (unsigned char *)(((uw)blk + sizeof(plug_image_t) + align - 1) & ~(align - 1));
  fpr_qaimg_t q = {(uw)base, n[1], n[2], n[3], memsz};
  fpr_elf_load_t ld = fpr_qaimg_place(&q, img.p, img.n, base, memsz);
  const char *bad = ld.ok ? fpr_qaimg_relocate(base, img.n, rel.p, rel.n) : ld.err;
  char why[512];
  why[0] = 0;
  if (!bad) bad = complete_imports(base, memsz, imp, why, sizeof why);
  if (bad) {
    buddy_free(blk);
    return fpr_mkresult(1, bad);
  }
  qos_plugin_t pl = {
      span_of(idv, "Sys.attachImage: id must be a String"),
      span_of(abiv, "Sys.attachImage: abi must be a String"),
      span_of(shav, "Sys.attachImage: sha must be a String"),
      img, (uint64_t)(uintptr_t)base, n[1], n[2], n[3], memsz,
      span_of(relshav, "Sys.attachImage: relsha must be a String"), rel, imp,
  };
  why[0] = 0;
  int64_t r = g_syscall(QOS_SYS_LOADQA, (const char *)&pl, sizeof pl, why, sizeof why);
  if (r <= 0) {
    buddy_free(blk); /* refused before any page changed protection */
    return fpr_mkresult(1, why[0] ? why : "plugin load failed");
  }
  plug_image_t *pi = (plug_image_t *)blk;
  pi->im.lo = (char *)blk - sizeof(uw);
  pi->im.hi = (char *)blk + buddy_block_usable_size(blk);
  pi->im.pid = 0;
  pi->im.owner = pi;
  pi->base = (uint64_t)(uintptr_t)base;
  pi->execsz = n[2];
  pi->ending = 0;
  pi->modtab = (const uw *)(uintptr_t)r;
  if (!fpr_pid_quiet) fpr_pid_quiet = plug_image_quiet;
  fpr_image_add(&pi->im);
  int attached = fpr_mod_attach(pi->modtab);
  if (attached == -2)
    return fpr_mkresult(1, "no memory for the module registry");
  if (attached)
    return fpr_mkresult(1, "module table has an unsupported interface schema (rebuild plugin)");
  return fpr_mkresult(0, "");
}
FPR_FN(fpr_g_Sys_x2eattachImage, h_sys_attach_image, 6);

/* Sys.compile <profile> <source> -> Ok reply | Err reason (worker-backed, ABI v21) */
static V h_sys_compile(V profv, V srcv) {
  fpr_confined_refuse("Sys.compile (the host compiler)");
  if (ISINT(profv) || TID(profv) != T_STR)
    fpr_cpanic("Sys.compile: profile must be a String");
  if (ISINT(srcv) || TID(srcv) != T_STR)
    fpr_cpanic("Sys.compile: source must be a String");
  if (!qos_hal->compile_submit || !qos_hal->compile_done || !qos_hal->compile_reply ||
      !qos_hal->compile_release)
    return fpr_mkresult(1, "this host has no compiler bridge");
  str_t *prof = (str_t *)profv;
  str_t *src = (str_t *)srcv;
  uint64_t plen = prof->len + 1 + src->len;
  char *req = (char *)fpr_alloc_raw(plen);
  for (uw i = 0; i < prof->len; i++) req[i] = (char)prof->bytes[i];
  req[prof->len] = '\n';
  for (uw i = 0; i < src->len; i++) req[prof->len + 1 + i] = (char)src->bytes[i];
  void *job = qos_hal->compile_submit(req, plen);
  if (!job) return fpr_mkresult(1, "compile request refused (the host has no compile worker, or no memory)");
  fpr_actor_cleanup_set(qos_hal->compile_release, job);
  while (!qos_hal->compile_done(job)) fpr_actor_sleep_us(2000);
  const char *b;
  int64_t r = qos_hal->compile_reply(job, &b);
  V out;
  if (r == -2) out = fpr_mkresult(1, "no compiler server (start qos-fprd daemon)");
  else if (r == -3) out = fpr_mkresult(1, "the compiler server stopped answering");
  else if (r < 3 || !b) out = fpr_mkresult(1, "compiler channel error");
  else if (b[0] == 'o' && b[1] == 'k' && b[2] == '\n') out = fpr_mkresultn(0, b + 3, (uw)r - 3);
  else if (r >= 4 && b[0] == 'e' && b[1] == 'r' && b[2] == 'r' && b[3] == '\n')
    out = fpr_mkresultn(1, b + 4, (uw)r - 4);
  else out = fpr_mkresult(1, "malformed compiler reply");
  fpr_actor_cleanup_clear(job);
  qos_hal->compile_release(job);
  return out;
}
FPR_FN(fpr_g_Sys_x2ecompile, h_sys_compile, 2);

/* Sys.storeReq <tag> <payload> -> Ok bytes | Err reason */
static V h_sys_store_req(V tagv, V payv) {
  fpr_confined_refuse("Sys.storeReq (the host's store)");
  if (!ISINT(tagv)) fpr_cpanic("Sys.storeReq: tag must be an Int");
  if (ISINT(payv) || TID(payv) != T_STR)
    fpr_cpanic("Sys.storeReq: payload must be a String");
  if (!g_syscall) return fpr_mkresult(1, "no syscall channel (standalone run)");
  str_t *s = (str_t *)payv;
  str_t *big;
  char *out = (char *)fpr_alloc_raw((V)QOS_STORE_SCRATCH); /* per-call buffer */
  sw r = qos_store_call_grow((sw (*)(uw, const char *, uw, char *, uw))g_syscall,
                             (uw)UNTAG(tagv), (const char *)s->bytes, s->len,
                             out, QOS_STORE_SCRATCH, &big);
  const char *why = big ? (const char *)big->bytes : out;
  V res = r >= 0 ? (big ? qos_store_ok_str(big) : fpr_mkresultn(0, out, (uw)r))
        : r == -2 ? fpr_mkresult(1, "no disk")
        : r == -5 ? fpr_mkresult(1, "storage outcome unknown")
        : fpr_mkresult(1, why[0] ? why : "storage error");
  if (big && r < 0) fpr_free((V)big);
  fpr_free_raw((V)out);
  return res;
}
FPR_FN(fpr_g_Sys_x2estoreReq, h_sys_store_req, 2);

/* ---- Helpers ---- */

static void qos_hart_thread(uint64_t i) { fpr_hart_secondary((int)i); }

static void qos_host_ring_sink(const char *line, uint64_t n) {
  fpr_logput(3, line, (uw)n);
}

static void qos_panic_persist(const char *msg, uw n) {
  /* Fatal diagnostics must not hang forever in a host storage syscall. */
  if (qos_hal && qos_hal->shutdown_begin) qos_hal->shutdown_begin();
  if (!g_syscall) return;
  static char rec[192];
  const char *pre = "sys/panic\n";
  uw p = 0;
  while (pre[p]) { rec[p] = pre[p]; p++; }
  if (n > sizeof rec - p) n = sizeof rec - p;
  for (uw i = 0; i < n; i++) rec[p + i] = msg[i];
  char out[8];
  g_syscall(2, rec, p + n, out, sizeof out);
}

static qos_span_t span_of(V v, const char *who) {
  if (ISINT(v) || TID(v) != T_STR) fpr_cpanic(who);
  str_t *s = (str_t *)v;
  return (qos_span_t){s->bytes, s->len};
}

static const qos_export_t *export_find(const unsigned char *n, uw len) {
  const qos_export_t *t = (const qos_export_t *)(qos_exports + 1);
  uw lo = 0, hi = qos_exports[0];
  while (lo < hi) {
    uw mid = lo + (hi - lo) / 2;
    const unsigned char *m = (const unsigned char *)t[mid].name;
    uw i = 0;
    while (i < len && m[i] && m[i] == n[i]) i++;
    int c = i == len ? (m[i] ? -1 : 0) : (!m[i] ? 1 : (n[i] < m[i] ? -1 : 1));
    if (c == 0) return &t[mid];
    if (c < 0) hi = mid; else lo = mid + 1;
  }
  return 0;
}

static uw dec(const unsigned char **p, const unsigned char *e) {
  uw v = 0;
  while (*p < e && **p >= '0' && **p <= '9') v = v * 10 + (uw)(*(*p)++ - '0');
  return v;
}

static qos_span_t list_str(V l, uw n, const char *who) {
  for (;;) {
    if (ISINT(l) || TID(l) != T_LIST || VAR(l) != 1) fpr_cpanic(who);
    if (n == 0) return span_of(*(V *)((char *)l + 8), who);
    l = *(V *)((char *)l + 8 + sizeof(uw));
    n--;
  }
}

static const char *complete_imports(unsigned char *base, uw memsz, qos_span_t imp,
                                    char *err, uw errcap) {
  const unsigned char *p = imp.p, *e = imp.p + imp.n;
  uw nerr = 0, missing = 0;
  const char *why = 0;
  while (p < e) {
    unsigned char kind = *p++;
    if (p < e && *p == ' ') p++;
    uw off = dec(&p, e);
    if (p < e && *p == ' ') p++;
    uw size = dec(&p, e);
    if (p < e && *p == ' ') p++;
    const unsigned char *nm = p;
    while (p < e && *p != '\n') p++;
    uw nlen = (uw)(p - nm);
    if (p < e) p++;
    if ((kind != 'c' && kind != 'd') || !nlen || off + size > memsz || off + size < off)
      return "the IMPORT section is malformed";
    const qos_export_t *x = export_find(nm, nlen);
    if (!x) {
      const char *pre = missing ? ", " : "the plugin needs ";
      for (const char *c = pre; *c && nerr + 1 < errcap; c++) err[nerr++] = *c;
      for (uw i = 0; i < nlen && nerr + 1 < errcap; i++) err[nerr++] = (char)nm[i];
      missing++;
      continue;
    }
    if (kind == 'c') {
      *(uw *)(void *)(base + off) = (uw)x->addr;
    } else {
      if (x->size != size) { why = "a data import's size differs from the app's (rebuild the plugin)"; continue; }
      __builtin_memcpy(base + off, (const void *)(uintptr_t)x->addr, size);
    }
  }
  if (missing) {
    const char *post = ", which this app does not export";
    for (const char *c = post; *c && nerr + 1 < errcap; c++) err[nerr++] = *c;
    err[nerr] = 0;
    return err;
  }
  return why;
}

static void plug_image_quiet(uw pid) {
  fpr_lock(&g_plug_lock);
  plug_image_t *pi = (plug_image_t *)fpr_image_of_pid(pid);
  if (!pi || pi->ending || fpr_pid_has_live(pid)) { fpr_unlock(&g_plug_lock); return; }
  pi->ending = 1;
  fpr_image_remove(&pi->im);
  fpr_unlock(&g_plug_lock);
  fpr_mod_detach(pi->modtab);
  if (g_syscall) {
    char err[128];
    qos_unload_t u = {pi->base, pi->execsz};
    err[0] = 0;
    if (g_syscall(QOS_SYS_UNLOADQA, (const char *)&u, sizeof u, err, sizeof err) < 0)
      fpr_cpanic(err[0] ? err : "plugin unload refused by the host");
  }
  buddy_free(pi);
}

static int digest_is(qos_span_t want, const unsigned char *a, uw an, const unsigned char *b, uw bn) {
  if (!want.n) return 1;
  if (want.n != 64) return 0;
  unsigned char d[32];
  qosp_sha256_pair(a, an, b, bn, d);
  static const char hx[] = "0123456789abcdef";
  for (int i = 0; i < 32; i++)
    if (want.p[2 * i] != hx[d[i] >> 4] || want.p[2 * i + 1] != hx[d[i] & 15]) return 0;
  return 1;
}
