/* Intent: C half of the QOS Portable host (`qosp`). Provides the `Host.*`
 * FP-RISC primitives declared in `qos/portable/qosp.fpr` (arena reservation,
 * QAR2 flat-image placement/relocation/mprotect, app entry, SHA-256, ABI/SDK
 * stamp), plus plugin code publication/unloading (`qosp_load_plugin`,
 * `qosp_unload_plugin`) and shutdown/readiness lifecycle hooks (`qosp_ready`,
 * `qosp_shutdown_*`). Launch policy (archive parsing, manifest, permission
 * gate) lives in `qosp.fpr`; HAL table wiring lives in `haltab.c`. */

/* host.c (portable) -- qosp's C half: the QOS Portable host (Linux and
 * macOS; x86-64, arm64, riscv64).  The launch policy -- reading the .qa,
 * the manifest and the permission gate -- is FP-RISC now
 * (portable/qosp.fpr, mods/qar, mods/manifest, mods/qaimg); this file
 * places the QAR2 flat image, publishes its code and runs it.  The
 * stage outline below predates that split: where it says "parse the
 * manifest, run the permission gate" and "elfload", read qosp.fpr and
 * "place the QAR2 image" (Host.loadImage).
 *
 *     qosp [--yes] [--trace] <app.qa>
 *
 * QOS Portable is NOT an OS: it is a hosting runtime that runs ONE
 * FP-RISC program, built for QOS-x86_64 (fprc --target=qx64) and
 * packaged as a .qa, by satisfying the program's std assumptions
 * through a HAL table -- the same relationship the JVM has to a .jar,
 * or System.qa has to a loaded process on virt.  The staging below
 * deliberately mirrors the QOS Native bootstrap's three stages, scaled
 * to what a host OS makes trivial:
 *
 *   Stage 1, Initializer -- test the "hardware" (can the fixed arena
 *     actually be mapped where the app was linked?), build the HAL
 *     table as in-memory C ABI functions (haltab.c).  TRACE output
 *     when asked, off by default, exactly the design's TRACE=TRUE.
 *   Stage 2, Loader -- read the .qa (the app owns the arena past its
 *     image, abi v12: no host allocator over it),
 *     parse the manifest, run the permission gate (required perms are
 *     compulsory: any denial refuses the launch, docs/2026-07-19-QA-FORMAT.md);
 *     reserve the image slot; elfload the QOS-x86_64 ELF into it;
 *     assemble the boot record (HAL table, heap grant, growth
 *     callback, serialized caps, storage syscall).
 *   Stage 3 -- hand control to the app's own entry: from here the
 *     app's OWN scheduler (its linked copy of actors.c) runs its
 *     actors on this thread; the host is dormant until the result
 *     comes back.  There is no Memory.qa/System.qa process tier here
 *     because there is only one program -- the growth callback IS the
 *     Memory.qa analogue, the syscall trampoline the System.qa one. */

#include "qos_abi.h"
#include "../app_id.h"  /* the id is a path component */
#include "park.h"
#include "snd_raw.h"
#include "blk_raw.h"
#include "hostlog.h"
/* runtime/core, compiled hosted into qosp (qaimg.c only: the host
 * keeps no allocator over the arena since abi v12) */
#include "fpr.h"

/* ---- the ABI stamp (kills the apps-qa desync class) -----------------
 * fprc stamps `abi = "<QOS_ABI_VERSION>.<codegenRev>"` into every
 * manifest at pack time; a mismatch used to be an undiagnosable crash
 * mid-run.  One honest line instead.  The rev here must track
 * Codegen.hs codegenRev (or be passed as -DQOSP_CODEGEN_REV). */
#ifndef QOSP_CODEGEN_REV
#define QOSP_CODEGEN_REV 7
#endif

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <time.h>
#include <unistd.h>

const qos_hal_t *qosp_hal_table(void);
void qosp_hal_set_smp(uint64_t nharts, int (*sh)(uint64_t, void (*)(uint64_t)));
void qosp_store_bind(const char *app_id);
int64_t qosp_store_call(uint64_t, const char *, uint64_t, char *, uint64_t);
void qosp_sha256(const unsigned char *msg, uint64_t n, unsigned char out[32]);
void qosp_sha256_pair(const unsigned char *, uint64_t, const unsigned char *, uint64_t, unsigned char[32]);
void hal_fault_altstack(void);  /* fprisc/machine/posix/hal.c: this thread's alternate signal stack */
/* fprisc/machine/posix/hal.c, linked here: the guard's check and its last words */
int hal_stack_guard_hit(void *lo, uint64_t size, void *addr);
void hal_stack_overflow_die(uint64_t id, uint64_t size);
extern void *(*qosp_app_stack_query)(uint64_t *id, uint64_t *size); /* haltab.c */
extern int fpr_posix_argc;
extern char **fpr_posix_argv;

/* Plugin publish and unload are serialized by store_mu in store.c. */
typedef struct published_plugin {
  uintptr_t base, end, exec_end;
  uint64_t execsz;
  struct published_plugin *next;
} published_plugin_t;

struct qosp_tls { void *hart; uint64_t a6, a7; };
struct hart_arg { uint64_t idx; void (*fn)(uint64_t); };

/* Every span a plugin names points into the app's own strings, hence into
 * the arena the host reserved for it.  Check that before reading through
 * one: the records are app-supplied, and a corrupt one must be refused,
 * not dereferenced.  The caps also keep the lengths printable (%.*s takes
 * an int) and the RELOC||IMPORT sum from wrapping. */
#define QOS_PLUGIN_ID_MAX 128u
#define QOS_PLUGIN_ABI_MAX 32u
#define QOS_PLUGIN_DIGEST_MAX 64u

static int g_trace;
static uint64_t g_arena_size;  /* 0: could not reserve address space for the arena */
/* where it landed: the published address when free, else anywhere (the image is relocatable) */
static uintptr_t g_arena_base;
static fpr_elf_load_t g_ld;    /* placed image (Host.loadImage) */
/* where it was placed: the arena's start */
static uintptr_t g_img_base;
/* x28 / the TLS hart slot are the APP's while this is set */
static int g_in_app;
static published_plugin_t *published_plugins; /* serialized by store_mu in store.c */

/* Shutdown watchdog & readiness state (see Helpers). */

/* SIGINT/SIGTERM are requests to the app, not calls into its scheduler.
 * The handler writes only a sig_atomic_t and a nonblocking self-pipe. An
 * independent host thread enforces the deadline even when every app hart is
 * stuck in a device call. The app may also arm it before normal shutdown.
 * Repeated requests do not reset that deadline. */
static volatile sig_atomic_t shutdown_signal;
static volatile sig_atomic_t shutdown_write_fd = -1;
static int shutdown_pipe[2] = {-1, -1};
static pthread_t shutdown_thread;
static int shutdown_thread_live, shutdown_thread_stop;
static int shutdown_ack = -1;
static int shutdown_software_begin;
static uint64_t shutdown_timeout_ms = 5000;
static const char *ready_path;

/* Multi-hart TLS & pthread pool. */
static __thread struct qosp_tls qosp_tls_blk;
static pthread_t hart_threads[QOSP_MAXHARTS];
static unsigned hart_nthreads;

#define TRACE(...) \
  do { if (g_trace) qos_hostlog("qosp: " __VA_ARGS__); } while (0)

static V res_ok_str(const char *s2, uw n);
static V res_err(const char *msg);
static const str_t *arg_str(V v, const char *who);
static V hash_sections(const str_t *a, const str_t *b);
static int span_is(qos_span_t a, const char *z);
static int digest_matches(qos_span_t expected, const unsigned char digest[32]);
static int span_in_arena(qos_span_t s);
static int shutdown_start(void);
static void shutdown_stop(void);
static void ready_clear(void);
static uint64_t qosp_tls_off(void);
static int start_hart_cb(uint64_t idx, void (*fn)(uint64_t));
static void join_harts(void);
static uint64_t resolve_nharts(void);
static int64_t enter_app(qos_app_entry_t entry, qos_boot_t *boot, char *result, uint64_t cap);
static void bus_handler(int sig, siginfo_t *info, void *vctx);

/* ---- Runtime hooks (called by fprisc/machine/posix) ---------------------- */

/* This Base runtime runs qosp itself on one hart. FPR_HARTS belongs to the
 * loaded application's workers (resolved below), not to the host's cap. */
const char *fpr_posix_harts_env(void) { return NULL; }

/* Reserve app arena address space before the host's own heap claims it.
 * QOSP_ARENA_MB caps it for exhaustion tests; QOSP_ARENA_ANYWHERE forces
 * relocation to a non-default address. */

/* Host.init : Bool -> Result String String -- fault reporting, and the
 * arena at its published address.  Ok "" | Err reason. */

/* The arena: address space RESERVED at the address app images are linked
 * for, committed by the OS as the app touches it -- so it has no size to
 * choose (it was ARENA_MB, 2048, and had to agree with a number linked into
 * every app).  Made before this host's own heap is reserved, which would
 * otherwise be free to land here (machine/posix hal_heap_before_reserve).
 * QOSP_ARENA_MB caps it for a run: a test of exhaustion. */
void hal_heap_before_reserve(void) {
  uw max = QOS_ARENA_MAX, min = QOS_ARENA_MIN, got = 0;
  const char *cap = getenv("QOSP_ARENA_MB");
  if (cap && atol(cap) > 0) max = min = (uw)atol(cap) << 20;
  /* the published address first (a hint: nothing is linked to it any more),
   * else anywhere the OS has the room -- the app image is relocatable
   * (2026-10-02; it was linked at QOS_SLOT_BASE, and a host whose ASLR slide
   * landed there had to re-exec itself) */
  void *p = getenv("QOSP_ARENA_ANYWHERE") ? 0 : fpr_heap_reserve((void *)QOS_ARENA_BASE, max, min, &got);
  /* QOSP_ARENA_ANYWHERE: the fallback on purpose (a test of the relocation) */
  if (!p) p = fpr_heap_reserve(0, max, min, &got);
  g_arena_size = p ? got : 0;
  g_arena_base = (uintptr_t)p;
}

/* ---- Host.* FP-RISC primitives (declared in qos/portable/qosp.fpr) ------- */

/* Host.init : Bool -> Result String String */
static V h_init(V tracev) {
  g_trace = BOOL_VAL(tracev);  /* Bool is a 010 small immediate (V_TRUE/V_FALSE) since fprisc 151b3eeb */
  if (getenv("QOSP_TRACE")) g_trace = 1;
  struct sigaction sa = {0};
  sa.sa_sigaction = bus_handler;
  sigemptyset(&sa.sa_mask);
  /* the faulting stack may be the exhausted one */
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigaction(SIGBUS, &sa, NULL);
  sigaction(SIGSEGV, &sa, NULL);
  if (shutdown_start()) return res_err("cannot initialize shutdown watchdog (QOSP_SHUTDOWN_MS must be 1..600000)");
  TRACE("stage 1 (initializer): arena at %#lx, %lu MiB of address space reserved\n",
        (unsigned long)g_arena_base, (unsigned long)(g_arena_size >> 20));
  if (!g_arena_size)
    return res_err("cannot reserve address space for the arena (QOSP_ARENA_MB caps it; a strict "
                   "overcommit or RWX policy refuses it)");
  const char *disk = getenv("FPR_DISK");
  if (disk && *disk && qos_blkraw_pages() <= 0)
    return res_err("cannot acquire requested disk (in use, unavailable, or invalid inherited lock)");
  return res_ok_str("", 0);
}
FPR_FN(fpr_g_Host_x2einit, h_init, 1);

/* Host.loadImage : String -> String -> String -> List Int -> String -> Result String String
 * the archive's path (assets resolve beside it), the sha its LOAD section
 * claims, its IMAGE section, LOAD's numbers as mods/qaimg.fpr read them, and
 * its RELOC section: place the image at the arena's start, move its address
 * words there, and publish its code r-x.  A fixed image (base != 0) is
 * refused unless the arena happens to be where it was linked. */
static V h_load_image(V pathv, V shav, V imgv, V numsv, V relv) {
  const str_t *path = arg_str(pathv, "Host.loadImage: path must be a String");
  const str_t *sha = arg_str(shav, "Host.loadImage: sha must be a String");
  const str_t *img = arg_str(imgv, "Host.loadImage: IMAGE must be a String");
  const str_t *rel = arg_str(relv, "Host.loadImage: RELOC must be a String (empty for a fixed image)");
  uw n[5];
  if (!fpr_list_ints(numsv, n, 5)) fpr_cpanic("Host.loadImage: nums must be [base, entry, execsz, rwoff, memsz]");
  char *cpath = malloc(path->len + 1); /* qos_snd keeps the pointer */
  if (!cpath) return res_err("out of memory");
  memcpy(cpath, path->bytes, path->len);
  cpath[path->len] = 0;
  qos_snd_set_assets(cpath); /* music and other assets resolve beside the .qa */
  (void)sha; /* plugins no longer need the shell's identity: they bind by name */

  uintptr_t dst = n[0] ? (uintptr_t)n[0] : ((g_arena_base + 0xFFFF) & ~(uintptr_t)0xFFFF);
  if (n[0] && (uintptr_t)n[0] != g_arena_base)
    return res_err("a fixed image linked for another address than the arena landed at -- rebuild it (relocatable)");
  if (!n[0] && rel->len == 0) return res_err("a relocatable image without a RELOC section");
  uintptr_t room = (g_arena_base + g_arena_size) - dst;
  fpr_qaimg_t q = {dst, n[1], n[2], n[3], n[4]};
  fpr_elf_load_t ld = fpr_qaimg_place(&q, img->bytes, img->len, (void *)dst, room < QOS_SLOT_SIZE ? room : QOS_SLOT_SIZE);
  if (!ld.ok) return res_err(ld.err);
  if (!n[0]) {
    const char *bad = fpr_qaimg_relocate((unsigned char *)dst, img->len, rel->bytes, rel->len);
    if (bad) return res_err(bad);
  }
  /* Publish the code: the arena is one rw anonymous mapping, and a page is
   * never writable and executable at once, so flip just the executable
   * prefix (the PF_X PT_LOADs) to r-x and leave the rest rw.  The linker
   * script puts .text first and the RW segment on its own 64 KiB-aligned
   * page, so the host-page round-up never captures a writable byte.  This
   * runs on EVERY host: a plain rw mapping is not executable on Linux
   * either.  The icache clear is needed on any arm64 host. */
  uintptr_t pg = (uintptr_t)getpagesize();
  /* the same spans the native loader checks (loader/process.c check_image):
   * code inside the image bytes, the entry inside the code -- and the r-x
   * pages end inside the image and the arena, so no heap page past the
   * image (nor anything past the arena) changes protection */
  if (n[2] == 0 || n[2] > img->len || n[1] >= n[2])
    return res_err("image LOAD spans inconsistent (code outside the image, or entry outside the code)");
  uintptr_t xend = ((uintptr_t)ld.exec_end + pg - 1) & ~(pg - 1);
  if (xend <= dst || ld.exec_end == 0)
    return res_err("image has no executable segment");
  if (xend > (uintptr_t)ld.image_end || xend > g_arena_base + g_arena_size)
    return res_err("the image's code pages run past the image -- relink with page-separated segments");
  if ((uintptr_t)ld.rw_start < xend)
    return res_err("executable pages would capture writable image data -- relink "
                   "with page-separated segments");
  if (mprotect((void *)dst, xend - dst, PROT_READ | PROT_EXEC))
    return res_err("mprotect(code, r-x) failed");
  TRACE("stage 2: image [%#lx..%p), entry %p, code r-x to %#lx\n",
        (unsigned long)dst, ld.image_end, ld.entry, (unsigned long)xend);
  __builtin___clear_cache((char *)dst, (char *)xend);
  g_img_base = dst;
  g_ld = ld;
  return res_ok_str("", 0);
}
FPR_FN(fpr_g_Host_x2eloadImage, h_load_image, 5);

/* Host.run : String -> String -> String -> Result String String
 * the app's id, its display name and its capability blob: bind the store,
 * build the boot record, start the harts and enter the loaded image.
 * Ok <main's result> | Err reason. */
static V h_run(V idv, V namev, V capsv) {
  const str_t *id = arg_str(idv, "Host.run: id must be a String");
  const str_t *name = arg_str(namev, "Host.run: name must be a String");
  const str_t *capss = arg_str(capsv, "Host.run: caps must be a String");
  if (!g_ld.ok) return res_err("Host.run before Host.loadImage");
  /* the id names qos-store/<id>.kv: one safe path component (qos/app_id.h;
   * the manifest parser refuses a bad one first, this is the same rule) */
  const char *badid = qos_app_id_invalid(id->bytes, id->len);
  if (badid) return res_err(badid);
  /* the app reads these for as long as it runs: out of this runtime's heap */
  char *cid = malloc(id->len + 1), *caps = malloc(capss->len + 1);
  if (!cid || !caps) return res_err("out of memory");
  memcpy(cid, id->bytes, id->len); cid[id->len] = 0;
  memcpy(caps, capss->bytes, capss->len); caps[capss->len] = 0;
  qosp_store_bind(cid);

  uint64_t arena_base = ((uint64_t)g_ld.image_end + 15) & ~15ull;
  uint64_t arena_size = (g_arena_base + g_arena_size) - arena_base;
  qos_boot_t boot = {
      .abi_version = QOS_ABI_VERSION,
      .hal = qosp_hal_table(),
      .heap_base = 0, /* v12: the app carves its own first slab */
      .heap_size = 0,
      .grow = 0,      /* v12: retired -- the arena is the app's */
      .caps = (const unsigned char *)caps,
      .caps_len = capss->len,
      .syscall_fn = qosp_store_call,
      .tls_off = qosp_tls_off(),
      .arena_base = (void *)arena_base,
      .arena_size = arena_size,
  };
  qosp_hal_set_smp(resolve_nharts(), start_hart_cb);
  /* the guaranteed first /logs/host line: which host, which app, how
   * many harts -- pends here, replays into the ring at registration */
  qos_hostlog("qosp: hosting %.*s (%" PRIu64 " harts, abi v%u)",
              (int)(name->len ? name->len : id->len),
              (const char *)(name->len ? name->bytes : id->bytes),
              resolve_nharts(), (unsigned)QOS_ABI_VERSION);
  TRACE("stage 3: entering the app (arena %#" PRIx64 " +%" PRIu64 " MiB, tls_off %" PRId64 ")\n",
        arena_base, arena_size >> 20, (int64_t)boot.tls_off);
  static char result[64 * 1024]; /* entry ABI buffer (docs/2026-09-19-BOUNDS.md) */
  fflush(stdout);
  g_in_app = 1;
  int64_t rc = enter_app((qos_app_entry_t)g_ld.entry, &boot, result, sizeof result);
  g_in_app = 0;
  join_harts(); /* every hart loop exited through fpr_process_done */
  ready_clear();
  int status = __atomic_load_n(&shutdown_ack, __ATOMIC_ACQUIRE);
  if (shutdown_signal || status >= 0) {
    if (status < 0) {
      fputs("qosp: app returned without shutdown acknowledgement\n", stderr);
      status = 1;
    } else {
      fprintf(stderr, "qosp: shutdown %s\n", status ? "failed" : "complete");
    }
    /* Keep the watchdog alive through exit handlers, including sound/TTY
     * cleanup. A cleanup that stalls still cannot exceed the deadline. */
    exit(status);
  }
  /* Software-initiated shutdown preserves main's result, keeping watchdog alive. */
  /* Software-initiated shutdown preserves main's result, but the same
   * deadline still covers host result output and all exit handlers. */
  if (!__atomic_load_n(&shutdown_software_begin, __ATOMIC_ACQUIRE)) shutdown_stop();
  if (rc) return res_err("the app entry rejected the boot record (abi mismatch?)");
  return res_ok_str(result, strlen(result));
}
FPR_FN(fpr_g_Host_x2erun, h_run, 3);

/* Host.log : String -> Unit -- one /logs/host line */
static V h_log(V sv) {
  const str_t *t = arg_str(sv, "Host.log: expected a String");
  qos_hostlog("%.*s", (int)t->len, (const char *)t->bytes);
  return V_UNIT;
}
FPR_FN(fpr_g_Host_x2elog, h_log, 1);

/* Host.abi : Unit -> String -- "<QOS_ABI_VERSION>.<codegenRev>", what this
 * host was built against; whether an archive's stamp is acceptable is
 * qosp.fpr's call */
static V h_abi(V u) {
  (void)u;
  char want[24];
  int n = snprintf(want, sizeof want, "%u.%u", (unsigned)QOS_ABI_VERSION, (unsigned)QOSP_CODEGEN_REV);
  return (V)fpr_mkstr((const uint8_t *)want, (uw)n);
}
FPR_FN(fpr_g_Host_x2eabi, h_abi, 1);

/* Host.sdkInfo : Unit -> String */

/* Release packagers query the actual binary without opening a disk. */
static V h_sdk_info(V u) {
  (void)u;
  char info[128];
  int n = snprintf(info, sizeof info, "{\"diskLockContract\":1,\"archiveDigestContract\":1,\"abi\":\"%u.%u\"}",
                   (unsigned)QOS_ABI_VERSION, (unsigned)QOSP_CODEGEN_REV);
  return (V)fpr_mkstr((const uint8_t *)info, (uw)n);
}
FPR_FN(fpr_g_Host_x2esdkInfo, h_sdk_info, 1);

/* Host.sha256 / Host.sha256Pair : lower-case hex */
static V h_sha256(V sv) {
  return hash_sections(arg_str(sv, "Host.sha256: expected a String"), 0);
}
static V h_sha256_pair(V a, V b) {
  return hash_sections(arg_str(a, "Host.sha256Pair: expected a String"),
                       arg_str(b, "Host.sha256Pair: expected a String"));
}
FPR_FN(fpr_g_Host_x2esha256, h_sha256, 1);
FPR_FN(fpr_g_Host_x2esha256Pair, h_sha256_pair, 2);

/* ---- Plugin publication / unloading (called by store.c tags 4 & 8) ------- */

/* Validate app-placed plugin spans, ABI stamp, overlap, and SHA-256 digests,
 * then flip code pages to r-x and return the module table's address. */
int64_t qosp_load_plugin(const qos_plugin_t *pl, char *err, uint64_t errcap) {
  /* sizes and spans first: nothing below reads through a span until it is
   * known to lie inside the arena, and no length that does not fit an int
   * (or a size_t sum) reaches printf/memcpy */
  if (pl->id.n > QOS_PLUGIN_ID_MAX || pl->abi.n > QOS_PLUGIN_ABI_MAX ||
      pl->sha.n > QOS_PLUGIN_DIGEST_MAX || pl->relsha.n > QOS_PLUGIN_DIGEST_MAX ||
      pl->imp.n > SIZE_MAX - 1 || pl->rel.n > SIZE_MAX - 1 - pl->imp.n ||
      !span_in_arena(pl->id) || !span_in_arena(pl->abi) || !span_in_arena(pl->sha) ||
      !span_in_arena(pl->relsha) || !span_in_arena(pl->img) ||
      !span_in_arena(pl->rel) || !span_in_arena(pl->imp)) {
    snprintf(err, errcap, "plugin: a name, digest or section span is invalid");
    return -1;
  }
  int idn = (int)pl->id.n;
  const char *id = (const char *)pl->id.p;
  char want[24];
  snprintf(want, sizeof want, "%u.%u", (unsigned)QOS_ABI_VERSION, (unsigned)QOSP_CODEGEN_REV);
  uintptr_t pg = (uintptr_t)getpagesize();
  uintptr_t lo = (uintptr_t)pl->base, hi = lo + pl->memsz;
  uintptr_t alo = g_arena_base, ahi = alo + g_arena_size;
  if (pl->memsz == 0 || hi < lo || lo < alo || hi > ahi) {
    snprintf(err, errcap, "plugin %.*s: not placed inside the app's arena", idn, id);
    return -1;
  }
  if (lo & (pg - 1)) {
    snprintf(err, errcap, "plugin %.*s: placed off a page boundary", idn, id);
    return -1;
  }
  /* the r-x span is the code's pages: the code lies inside the image bytes
   * the app copied (native check_image: execsz <= IMAGE <= memsz), and its
   * last page ends inside the image -- past it is the app's heap (the block
   * is not page-padded), which must not turn read-only under its owner */
  if (pl->execsz == 0 || pl->execsz > pl->img.n || pl->img.n > pl->memsz) {
    snprintf(err, errcap, "plugin %.*s: LOAD spans inconsistent (code outside its image)", idn, id);
    return -1;
  }
  uintptr_t xend = (lo + pl->execsz + pg - 1) & ~(pg - 1);
  if (xend < lo || xend > hi || xend > ahi) {
    snprintf(err, errcap, "plugin %.*s: its code pages run past the image", idn, id);
    return -1;
  }
  if (pl->entry >= pl->memsz || (pl->rwoff < pl->memsz && lo + pl->rwoff < xend)) {
    snprintf(err, errcap, "plugin %.*s: its code and writable data share a page", idn, id);
    return -1;
  }
  if (!span_is(pl->abi, want)) {
    snprintf(err, errcap, "abi mismatch: plugin %.*s built for %.*s, this host is %s "
             "-- rebuild the plugin", idn, id, (int)pl->abi.n, (const char *)pl->abi.p, want);
    return -1;
  }
  if (g_img_base && lo < (uintptr_t)g_ld.image_end && g_img_base < hi) {
    snprintf(err, errcap, "plugin overlaps the running process image");
    return -1;
  }
  for (published_plugin_t *p = published_plugins; p; p = p->next) {
    if (lo < p->end && p->base < hi) {
      snprintf(err, errcap, "plugin overlaps a published image");
      return -1;
    }
  }
  /* the image is what its LOAD section says it is, or it does not load */
  if (pl->sha.n) {
    unsigned char d[32];
    qosp_sha256(pl->img.p, pl->img.n, d);
    if (!digest_matches(pl->sha, d)) {
      snprintf(err, errcap, "plugin %.*s: IMAGE sha256 mismatch (corrupt archive)", idn, id);
      return -1;
    }
  }
  /* ...and its relocations and imports are what LOAD says they are */
  if (pl->relsha.n) {
    unsigned char d[32];
    qosp_sha256_pair(pl->rel.p, pl->rel.n, pl->imp.p, pl->imp.n, d);
    if (!digest_matches(pl->relsha, d)) {
      snprintf(err, errcap, "plugin %.*s: RELOC sha256 mismatch (corrupt archive)", idn, id);
      return -1;
    }
  }
  published_plugin_t *record = malloc(sizeof *record);
  if (!record) {
    snprintf(err, errcap, "plugin publication: out of memory");
    return -1;
  }
  if (mprotect((void *)lo, xend - lo, PROT_READ | PROT_EXEC)) {
    free(record);
    snprintf(err, errcap, "plugin mprotect: %s", strerror(errno));
    return -1;
  }
  *record = (published_plugin_t){lo, hi, xend, pl->execsz, published_plugins};
  published_plugins = record;
  __builtin___clear_cache((char *)lo, (char *)xend);
  qos_hostlog("[qosp] plugin %.*s (%llu B): published at %#lx-%#lx, table at %#lx",
              idn, id, (unsigned long long)pl->img.n, (unsigned long)lo,
              (unsigned long)hi, (unsigned long)(lo + pl->entry));
  return (int64_t)(lo + pl->entry);
}

/* syscall tag 8: the image's process ended and the app frees its block;
 * restore write access only to a matching publication's executable pages. */
int64_t qosp_unload_plugin(const qos_unload_t *u, char *err, uint64_t errcap) {
  published_plugin_t **link = &published_plugins;
  while (*link && ((*link)->base != u->base || (*link)->execsz != u->execsz))
    link = &(*link)->next;
  if (!*link) {
    snprintf(err, errcap, "unload: not a published plugin range");
    return -1;
  }
  published_plugin_t *record = *link;
  uintptr_t lo = record->base, xend = record->exec_end;
  if (mprotect((void *)lo, xend - lo, PROT_READ | PROT_WRITE)) {
    snprintf(err, errcap, "unload mprotect: %s", strerror(errno));
    return -1;
  }
  *link = record->next;
  free(record);
  qos_hostlog("[qosp] plugin at %#lx-%#lx: its process ended, pages writable again",
              (unsigned long)lo, (unsigned long)xend);
  return 0;
}

/* ---- Shutdown & readiness hooks (wired into haltab.c) -------------------- */

int qosp_shutdown_requested(void) { return shutdown_signal; }

void qosp_shutdown_begin(void) {
  __atomic_store_n(&shutdown_software_begin, 1, __ATOMIC_RELEASE);
  const char byte = 1;
  (void)write(shutdown_pipe[1], &byte, 1);
}

void qosp_shutdown_complete(int status) {
  /* Explicit completion terminates the app even without an earlier signal.
   * Keep the deadline active through the resulting host exit cleanup. */
  qosp_shutdown_begin();
  /* Repeated completion cannot turn a reported failure into success. */
  if (status) __atomic_store_n(&shutdown_ack, 1, __ATOMIC_RELEASE);
  else {
    int pending = -1;
    (void)__atomic_compare_exchange_n(&shutdown_ack, &pending, 0, 0,
                                       __ATOMIC_RELEASE, __ATOMIC_RELAXED);
  }
}

int qosp_ready(void) {
  if (!ready_path || !*ready_path || shutdown_signal ||
      __atomic_load_n(&shutdown_software_begin, __ATOMIC_ACQUIRE)) return 0;
  size_t n = strlen(ready_path) + 40;
  char *tmp = malloc(n);
  if (!tmp) return -1;
  snprintf(tmp, n, "%s.%ld.tmp", ready_path, (long)getpid());
  int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL, 0644);
  int result = -1;
  if (fd >= 0) {
    char pid[32];
    int count = snprintf(pid, sizeof pid, "%ld\n", (long)getpid());
    ssize_t written = write(fd, pid, (size_t)count);
    int closed = close(fd);
    if (written == count && !closed && !shutdown_signal &&
        !__atomic_load_n(&shutdown_software_begin, __ATOMIC_ACQUIRE) && !rename(tmp, ready_path)) result = 0;
    (void)unlink(tmp);
  }
  free(tmp);
  return result;
}

/* ---- Helpers ---- */

/* Shutdown watchdog: SIGINT/SIGTERM write only sig_atomic_t + self-pipe; an
 * independent host thread enforces the deadline even if all app harts block. */
static uint64_t shutdown_clock_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void shutdown_handler(int sig) {
  int saved_errno = errno;
  if (!shutdown_signal) shutdown_signal = sig;
  int fd = shutdown_write_fd;
  if (fd >= 0) { const char byte = 1; (void)write(fd, &byte, 1); }
  errno = saved_errno;
}

static void ready_clear(void) {
  if (ready_path && *ready_path) (void)unlink(ready_path);
}

static void *shutdown_watch(void *unused) {
  (void)unused;
  uint64_t began = 0;
  for (;;) {
    if (__atomic_load_n(&shutdown_thread_stop, __ATOMIC_ACQUIRE)) return 0;
    if ((shutdown_signal || __atomic_load_n(&shutdown_software_begin, __ATOMIC_ACQUIRE)) && !began)
      began = shutdown_clock_ms();
    if (began && shutdown_clock_ms() - began >= shutdown_timeout_ms) {
      /* No logging, TTY restoration or unlink here: each may block. The
       * supervisor interprets 124 as forced/unconfirmed and clears its
       * readiness marker. A stale PID is never a new child's readiness. */
      _exit(124);
    }
    struct pollfd p = {shutdown_pipe[0], POLLIN, 0};
    (void)poll(&p, 1, 10);
    if (p.revents & POLLIN) { char bytes[64]; (void)read(p.fd, bytes, sizeof bytes); }
  }
}

static int shutdown_start(void) {
  const char *ms = getenv("QOSP_SHUTDOWN_MS");
  if (ms && *ms) {
    char *end;
    unsigned long value = strtoul(ms, &end, 10);
    if (*end || value < 1 || value > 600000) return -1;
    shutdown_timeout_ms = value;
  }
  ready_path = getenv("QOSP_READY_FILE");
  ready_clear(); /* a previous process's marker is never readiness */
  if (pipe(shutdown_pipe)) return -1;
  for (int i = 0; i < 2; i++) {
    if (fcntl(shutdown_pipe[i], F_SETFD, FD_CLOEXEC) < 0 ||
        fcntl(shutdown_pipe[i], F_SETFL, O_NONBLOCK) < 0) return -1;
  }
  shutdown_write_fd = shutdown_pipe[1];
  struct sigaction sa = {0};
  sa.sa_handler = shutdown_handler;
  sigemptyset(&sa.sa_mask);
  sigaddset(&sa.sa_mask, SIGINT);
  sigaddset(&sa.sa_mask, SIGTERM);
  if (sigaction(SIGINT, &sa, 0) || sigaction(SIGTERM, &sa, 0)) return -1;
  if (pthread_create(&shutdown_thread, 0, shutdown_watch, 0)) return -1;
  shutdown_thread_live = 1;
  return 0;
}

static void shutdown_stop(void) {
  if (!shutdown_thread_live) return;
  __atomic_store_n(&shutdown_thread_stop, 1, __ATOMIC_RELEASE);
  const char byte = 0;
  (void)write(shutdown_pipe[1], &byte, 1);
  pthread_join(shutdown_thread, 0);
  shutdown_thread_live = 0;
  shutdown_write_fd = -1;
  close(shutdown_pipe[0]); close(shutdown_pipe[1]);
}

/* Multi-hart TLS & pthread workers */

/* v12: no grow callback.  The app owns the arena past its image and
 * runs its own buddy behind its memory actor (fprisc docs/2026-08-25-MEMORY.md); the
 * host's buddy, the grow mutex, and the grow trace went with it. */

/* ---- multi-hart (ABI v2) --------------------------------------------
 * The TLS borrow block: one per hart THREAD, host __thread -- the app
 * indexes it through the thread pointer plus the constant displacement
 * published in the boot record (static TLS: same in every thread).
 * Layout is pinned by qos_abi.h: {hart, a6, a7} at 0/8/16. */
static uint64_t qosp_tls_off(void) {
  return (uint64_t)((char *)&qosp_tls_blk -
                    (char *)__builtin_thread_pointer());
}

/* start_hart: pthread_create done host-side (the app is freestanding).
 * The trampoline touches the borrow block (forcing nothing -- static
 * TLS always exists -- but documenting the dependency) and calls the
 * app's hart entry; the thread returns when the app world ends
 * (fpr_process_done fails every hart loop), and main joins them all
 * after the entry returns. */
static void *hart_tramp(void *p) {
  struct hart_arg a = *(struct hart_arg *)p;
  free(p);
  qosp_tls_blk.hart = 0; /* app's fpr_set_tp fills it */
  hal_fault_altstack();  /* alternate signal stack is per thread */
  a.fn(a.idx);
  return 0;
}

static int start_hart_cb(uint64_t idx, void (*fn)(uint64_t)) {
  if (hart_nthreads >= QOSP_MAXHARTS) return -1;
  struct hart_arg *a = malloc(sizeof *a);
  if (!a) return -1;
  a->idx = idx; a->fn = fn;
  if (pthread_create(&hart_threads[hart_nthreads], 0, hart_tramp, a)) {
    free(a);
    return -1;
  }
  hart_nthreads++;
  return 0;
}

static void join_harts(void) {
  for (unsigned i = 0; i < hart_nthreads; i++)
    pthread_join(hart_threads[i], 0);
  hart_nthreads = 0;
}

/* the resolved live-hart count: FPR_HARTS env wins, else the online
 * core count -- "auto detect the host's n cores and spawn that many
 * pthread harts".  The app clamps again to its own compile-time cap. */
static uint64_t resolve_nharts(void) {
  const char *e = getenv("FPR_HARTS");
  long n = 0;
  if (e && *e) n = strtol(e, 0, 10);
  if (n <= 0) n = sysconf(_SC_NPROCESSORS_ONLN);
  if (n < 1) n = 1;
  if (n > QOSP_MAXHARTS) n = QOSP_MAXHARTS;
  return (uint64_t)n;
}

/* Save/restore host's x28 around freestanding app entry on arm64. */

/* the app's entry is freestanding code that keeps ITS hart in x28 and does
 * not restore ours; this program's own hart lives there too */
static int64_t enter_app(qos_app_entry_t entry, qos_boot_t *boot, char *result, uint64_t cap) {
#if defined(__aarch64__)
  volatile uint64_t mine;
  __asm__ volatile("mov x9, x28\n" "str x9, %0" : "=*m"(mine) : : "x9");
  int64_t rc = entry(boot, result, cap);
  __asm__ volatile("ldr x9, %0\n" "mov x28, x9" : : "*m"(mine) : "x9");
  return rc;
#else
  return entry(boot, result, cap);
#endif
}

/* Fault handler: detect actor stack guard hit first, else report fatal PC. */
static void bus_handler(int sig, siginfo_t *info, void *vctx) {
  /* first: did an actor run off its stack?  The app's runtime knows which
   * one is running on this hart; this file is built -ffixed-x28 on arm64,
   * so the app's hart register is still what the faulting code left. */
  if (g_in_app && qosp_app_stack_query) {
    uint64_t id = 0, size = 0;
    void *lo = qosp_app_stack_query(&id, &size);
    if (hal_stack_guard_hit(lo, size, info->si_addr)) hal_stack_overflow_die(id, size);
  }
  /* Diagnostic only: report where the app faulted, then die.  The arena
   * is plain rw with an r-x code prefix (see stage 2), so any fault here
   * is a real bug in the app or the loader, not a protection artifact. */
  ucontext_t *uc = (ucontext_t *)vctx;
#ifdef __APPLE__
  uintptr_t pc = uc ? uc->uc_mcontext->__ss.__pc : 0;
#elif defined(__linux__) && defined(__aarch64__)
  uintptr_t pc = uc ? uc->uc_mcontext.pc : 0;
#elif defined(__linux__) && defined(__riscv)
  uintptr_t pc = uc ? uc->uc_mcontext.__gregs[REG_PC] : 0;
#else
  uintptr_t pc = 0; (void)uc;
#endif
  void *addr = info ? info->si_addr : 0;
  int in_image = (g_img_base && pc >= g_img_base && pc < (uintptr_t)g_ld.image_end);
  /* DELIBERATELY bare stderr: a fault handler must not take the
   * app's locks (the fault may BE inside fpr_logput); the app-side
   * error ring + #24 persist already cover app panics. */
  fprintf(stderr, "qosp: fatal %s: addr=%p pc=%#lx in_image=%d image_base=%#lx\n",
          sig == SIGBUS ? "SIGBUS" : "SIGSEGV", addr, (unsigned long)pc,
          in_image, (unsigned long)g_img_base);
#if defined(__linux__) && defined(__aarch64__)
  if (uc) fprintf(stderr, "qosp: fault lr=%#lx sp=%#lx x0=%#lx\n",
                  (unsigned long)uc->uc_mcontext.regs[30],
                  (unsigned long)uc->uc_mcontext.sp,
                  (unsigned long)uc->uc_mcontext.regs[0]);
#endif
  fflush(stderr);
  _exit(139);
}

/* Span, digest, and FP-RISC value helpers */

/* ---- publishing a plugin's code (syscall tag 4, qos_abi.h) ------------
 * The APP places a plugin: it takes a block from its own buddy, copies the
 * image in, moves its address words and completes its imports by name from
 * its own export table (qos/appside/entry.c h_sys_attach_image,
 * docs/2026-10-01-IMPORT-TABLE.md).  What only the host can do is make the
 * code executable: the arena is one rw mapping, and a page is never
 * writable and executable at once.  So the host checks what it is asked to
 * publish -- built for this ABI, the bytes the archive claims, inside the
 * app's arena, its code on pages of its own -- flips the code to r-x,
 * clears the instruction cache, and hands back the module table's address.
 * Nothing about a plugin is tied to an address or to one app build. */
static int span_is(qos_span_t a, const char *z) {
  uint64_t n = strlen(z);
  return a.n == n && !memcmp(a.p, z, n);
}

static int digest_matches(qos_span_t expected, const unsigned char digest[32]) {
  static const char digits[] = "0123456789abcdef";
  if (expected.n != 64) return 0;
  for (size_t i = 0; i < 32; i++) {
    if (expected.p[2*i] != digits[digest[i] >> 4] ||
        expected.p[2*i + 1] != digits[digest[i] & 15]) return 0;
  }
  return 1;
}

static int span_in_arena(qos_span_t s) {
  uintptr_t lo = g_arena_base, hi = lo + g_arena_size;
  uintptr_t p = (uintptr_t)s.p;
  if (s.n == 0) return 1;
  if (g_arena_size == 0 || p < lo || p > hi) return 0;
  return s.n <= (uint64_t)(hi - p);
}

/* Host.sha256 : String -> String -- lower-case hex */
static V hash_sections(const str_t *a, const str_t *b) {
  unsigned char d[32];
  char hex[64];
  qosp_sha256_pair(a->bytes, a->len, b ? b->bytes : 0, b ? b->len : 0, d);
  for (int i = 0; i < 32; i++) {
    hex[2 * i] = "0123456789abcdef"[d[i] >> 4];
    hex[2 * i + 1] = "0123456789abcdef"[d[i] & 15];
  }
  return (V)fpr_mkstr((const uint8_t *)hex, 64);
}

/* THE HOST'S PRIMITIVES.  qosp is an FP-RISC program (portable/qosp.fpr):
 * it reads the archive, interprets the manifest, gates the abi, verifies
 * the image, asks for permissions and builds the capability blob -- with
 * the same modules the kernel launches with.  What is left here is what
 * only C on this OS can do: map memory at an address, hash, place and
 * protect an image, and hand the machine to it.  Each is declared in
 * qosp.fpr as a signature with no definition. */
static V res_ok_str(const char *s2, uw n) { return fpr_mkresultn(0, s2, n); }
static V res_err(const char *msg) { return fpr_mkresultn(1, msg, strlen(msg)); }
static const str_t *arg_str(V v, const char *who) {
  if (ISINT(v) || TID(v) != T_STR) fpr_cpanic(who);
  return (const str_t *)v;
}
