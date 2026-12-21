/* Intent: Native QOS process entry point (`fpr_process_entry`) compiled into
 * loadable `.qa` process images in place of `crt0.S`. Supports the shared-plane
 * boot path (spawning `proc_root` as a pid-tagged ACB on the kernel's scheduler
 * after checking plane ABI versions) and the legacy single-hart nested path
 * (saving/restoring caller `tp`). Exports `qos_process_net_owner` and `Sys.caps`,
 * `Sys.storeReq`, and `Sys.ns`. Paired with `loader/process.c`. */

/* proc_entry.c -- the process entry point (the retired docs/PROCESS-LOADING.md, removed in 4707a87).
 *
 * Compiled into an APP image in place of crt0.S. `fpr_process_entry`
 * is a PLAIN CALLABLE C FUNCTION (link-app.ld's ENTRY() just points
 * the ELF header's e_entry at it -- no assembly needed, since we are
 * not booting hardware here, we're being called by an already-running
 * loader on an already-running hart).
 *
 * What it does NOT do, on purpose, contrasted with crt0.S:
 *   - no secondary-hart wfi-park dance: on the SHARED PLANE (the
 *     normal path now) the process has no harts of its own at all --
 *     its actors are transparent pid-tagged ACBs in the kernel's
 *     per-hart queues, donated and stolen across every live hart like
 *     System.qa's own; the legacy branch below is single-hart
 *   - no fpr_rvv_enable() call (mstatus.VS is hart-global; if the
 *     loader's hart already enabled it, it's already on for us)
 *   - no reading of fixed _heap_start/_heap_end linker symbols for the
 *     heap -- the CALLER hands us our arena, because it came from
 *     System.qa's buddy allocator, not from our own link */

#include "fpr.h"
#define QOS_STORE_ABI_RUNTIME
#include "../store_abi.h"
/* the shared-plane boot blob (process.c passes it; NULL = legacy
 * nested-scheduler mode).  With a plane, this image's actors are
 * TRANSPARENT ACBs: spawned into the kernel's per-hart queues with
 * this process's pid, donated/stolen like any of System.qa's own. */
#include "shared_boot.h"

typedef qos_shared_boot_t fpr_shared_boot_t;

/* No shared reply buffer: a static 256 KiB one used to be every call's,
 * and the kernel trampoline does not serialize a process's calls, so two
 * of its actors on different harts could read each other's reply.  Each
 * call now brings its own (from its own heap) and grows past it. */
#define QOS_STORE_SCRATCH (64u * 1024)

extern V fpr_fn_main(void);
extern V fpr_prim_fn_str(V v);  /* runtime.c: render, same as print */

static const unsigned char *g_caps_bytes;
static uw g_caps_len;
/* the storage syscall (System.qa's trampoline): tag 2 = kv append,
 * tag 3 = kv replay.  The FPRISC surface is Sys.storeReq. */
#ifdef QOS_PROCESS_HOST_IO
/* The process has no UART of its own. The kernel owns its serial protocol
 * and converts raw CLINT ticks to the common 10 MHz timebase. */
static void (*process_putc)(char);
static uint64_t (*process_mtime)(void);
void hal_putc(char c) { if (process_putc) process_putc(c); }
uint64_t hal_mtime(void) { return process_mtime ? process_mtime() : 0; }
#endif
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
  /* tp is a PHYSICAL CPU REGISTER, global to the hart -- fpr_set_tp
   * below repoints it at OUR OWN fpr_harts[0] so this image's
   * fpr_hart()/fpr_alloc work correctly while we run. But the CALLER
   * (System.qa) relies on tp pointing at ITS OWN hart struct for its
   * OWN fpr_alloc calls, and does not expect a plain function call to
   * silently repoint a register out from under it. Save it here,
   * restore it right before returning (every exit path -- there is
   * only one, the end of this function) or every fpr_alloc call in
   * System.qa after this returns reads through tp into the now-freed
   * process slot: hp/heap_end become garbage, and the FIRST symptom is
   * a spurious "heap exhausted" (or worse, silent corruption) with no
   * apparent connection to process loading at all. */
  fpr_hart_t *caller_h;
  __asm__ volatile("mv %0, tp" : "=r"(caller_h));
  fpr_shared_boot_t *sb = (fpr_shared_boot_t *)shared_boot;
  /* elfload.c already zeroes each segment's memsz-filesz tail, which
   * covers .bss when the linker merges it into the same PT_LOAD as
   * .data (the common case with this MEMORY layout's single rwx
   * region) -- clearing it again here is cheap and makes this function
   * correct on its own, independent of that merging detail. */
  for (char *p = _bss_start; p < _bss_end; p++) *p = 0;

  if (sb) {
    /* SHARED PLANE: no private harts, no nested hart loop, no tp
     * repoint -- the root actor is spawned into the kernel's queues
     * with our pid and runs whenever a hart picks it up.  Pools grow
     * from the shared buddy (fpr_alloc's fpr_plane_memory branch), so the
     * kernel reaps our acbs exactly like its own. */
#ifdef QOS_PROCESS_HOST_IO
    if (!sb->putc || !sb->mtime) {
      sb->refused = "missing host console or timebase";
      sb->root = 0;
      return V_UNIT;
    }
    process_putc = sb->putc;
    process_mtime = sb->mtime;
#endif
    g_caps_bytes = caps;
    g_caps_len = caps_len;
    g_syscall = syscall_fn;
    g_reply = (V)sb->reply;
    g_on_exit = sb->on_exit;
    g_ns = (V)sb->ns;
    g_net_owner = sb->net_abi == QOS_NET_BOOT_ABI ? sb->net_owner : 0;
    /* the two plane contracts, each at the version this image was
     * compiled against -- otherwise refuse to start: no actor is
     * spawned, the kernel reads `refused` and frees the image */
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
    /* OUR OWN statics window: the shared span (heap_lo..heap_hi)
     * covers the slot this image is loaded into, but our code/rodata/
     * data/bss cells have no alloc preheaders -- register the window
     * so this image's own in_heap tests skip them too (fpr.h) */
    {
      extern char _proc_image_start[], _proc_image_end[];
      fpr_static_lo = _proc_image_start;
      fpr_static_hi = _proc_image_end;
    }
    (void)heap_base; (void)heap_size; (void)grow;
    /* the root pap must be a PREHEADERED heap cell: spawn deep-copies
     * its entry pap, and the copier derives each cell's byte count
     * from the 16-byte allocation preheader.  An image static sits
     * inside the proc arena (so fpr_in_heap says yes) but has no
     * preheader -- the garbage "size" there once asked the copier for
     * ~250 MB.  tp still points at the CALLER's hart here, so this
     * allocates from the launcher actor's pool, exactly where a spawn
     * argument written in System.qa's own code would live. */
    pap0_t *root = (pap0_t *)fpr_alloc(sizeof(pap0_t) + sizeof(V));
    root->tid = T_PAP;
    root->var = 0;
    root->fn = (uw)proc_root;
    root->arity = 1;
    root->nargs = 0;
    *(V *)((char *)root + sizeof(pap0_t)) = 0;
    sb->root = (void *)fpr_plane_actors->spawn_pid((V)root, sb->pid);
    return V_UNIT;  /* launched; the result arrives as a message */
  }

  /* Legacy single-hart nested scheduler path (restores caller's tp on exit). */
  fpr_hart_t *h = &fpr_harts[0];
  h->id = 0;
  /* slab refactor: the loader's grant IS this process's first slab --
   * same pool machinery as a machine boot, different lower allocator
   * (grants instead of buddy; see fpr_alloc's process branch). */
  fpr_pool_init(&h->pool, 0);  /* buckets carved from the slab below */
  {
    fpr_slab_t *sl = (fpr_slab_t *)heap_base;
    sl->next = 0;
    sl->owner = &h->pool;
    sl->escaped = 0;
    sl->holds = 0;
    sl->hp = fpr_slab_start(sl);
    sl->end = (char *)heap_base + heap_size;
    h->pool.cur = sl;
    /* buckets are OUT-OF-LINE since the reclamation refactor (fpr.h:
     * `void **buckets`, recycled via fpr_bkt_take/bkt_put).  This
     * function predated that and zeroed buckets[i] as if the array
     * were inline -- 512 stores through the NULL left by the bss
     * clear, into unmapped low memory with no trap handler: the hart
     * wedged silently at every process launch.  fpr_bkt_take can't
     * serve us yet (fpr_is_process/grow aren't set until below, so it
     * would take the buddy path), and a 4 KiB grant round-trip is
     * silly when we are sitting on a fresh multi-hundred-KiB slab:
     * carve the array from our own slab -- it is part of this
     * process's fixed footprint and dies with the slot. */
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
  fpr_actors_init();  /* spawns actor 0 (main), enqueues it on hart 0 */
  /* runs hart_loop; returns when actor 0 finishes
   * (fpr_is_process routes the exit through
   * fpr_process_done instead of fpr_exit's halt --
   * see the essay in actors.c) */
  fpr_hart_main(0);
  /* fpr_process_result_get() reads THIS IMAGE's own actors.c copy of
   * fpr_process_result -- correct here because THIS image is the one
   * that just set it. Returning it (not leaving the caller to call the
   * same-named function itself) matters: the caller is a DIFFERENT
   * compiled image with its OWN same-named, unrelated copy of that
   * function and static -- calling it there would read garbage. */
  V result = fpr_process_result_get();
  /* give the physical register back before returning */
  fpr_set_tp(caller_h); /* restore physical tp register before returning */
  return result;
}

V qos_process_net_owner(void) { return g_net_owner ? g_net_owner() : TAG(0); }

/* ---- Sys.* FP-RISC primitives -------------------------------------------- */

/* the granted capability blob (System.qa serializes "appid\nurl mode\n"
 * lines).  Stashed at entry; the FPRISC side reads it via Sys.caps and
 * enforces its own gate -- equal strength to the co-compiled model,
 * since neither has hardware isolation behind it. */
static V h_sys_caps(V d) {
  (void)d;
  return (V)fpr_mkstr(g_caps_bytes ? g_caps_bytes : (const unsigned char *)"", g_caps_len);
}
FPR_FN(fpr_g_Sys_x2ecaps, h_sys_caps, 1);

/* Sys.ns 0 -> the namespace actor: the one handle a process is given, and
 * everything else it reaches is a url opened there (its grants were
 * recorded under its pid before it ran).  0 when the kernel bound none. */
static V h_sys_ns(V d) { (void)d; return g_ns ? g_ns : TAG(0); }
FPR_FN(fpr_g_Sys_x2ens, h_sys_ns, 1);

static V h_sys_store_req(V tagv, V payv) {
  if (!ISINT(tagv)) fpr_cpanic("Sys.storeReq: tag must be an Int");
  if (ISINT(payv) || TID(payv) != T_STR) fpr_cpanic("Sys.storeReq: payload must be a String");
  if (!g_syscall) return fpr_mkresult(1, "no syscall channel (standalone run)");
  str_t *s = (str_t *)payv;
  /* a reply larger than the scratch comes back as -6 + its size and lands in
   * a String that large (store_abi.h); it used to be truncated silently */
  str_t *big;
  char *out = (char *)fpr_alloc_raw((V)QOS_STORE_SCRATCH); /* per-call buffer */
  sw r = qos_store_call_grow(g_syscall, (uw)UNTAG(tagv), (const char *)s->bytes, s->len,
                             out, QOS_STORE_SCRATCH, &big);
  const char *why = big ? (const char *)big->bytes : out;
  V res = r >= 0 ? (big ? qos_store_ok_str(big) : fpr_mkresultn(0, out, (uw)r))
        : r == -2 ? fpr_mkresult(1, "no disk")
        : r == -3 ? fpr_mkresult(1, "storage: unknown request tag")
        : fpr_mkresult(1, why[0] ? why : "storage error");  /* the reason, as the kernel wrote it */
  if (big && r < 0) fpr_free((V)big);
  fpr_free_raw((V)out);
  return res;
}
FPR_FN(fpr_g_Sys_x2estoreReq, h_sys_store_req, 2);

/* ---- Helpers ---- */

/* Root ACB body: run main, deliver rendered string as Ok T_RESULT to launcher. */

/* the root ACB's body: run main, ship the result as a T_RESULT (the
 * launcher's receiveRes picks it out of any interleaving), tell the
 * loader the slot is quiescent, die like any actor */
static V proc_root(V self) {
  V r = fpr_prim_fn_str(fpr_fn_main());
  /* Force a preheadered heap copy so send's deep copier never reads rodata. */
  /* force a preheadered heap copy: main may return a rodata literal
   * (fpr_prim_fn_str returns strings by identity), and send's deep
   * copy sizes every cell from its 16-byte allocation preheader --
   * which image statics, though inside the in_heap span, don't have */
  str_t *rs = (str_t *)r;
  r = (V)fpr_mkstr(rs->bytes, rs->len);
  hdr_t *res = (hdr_t *)fpr_alloc(8 + sizeof(uw));
  res->tid = T_RESULT;
  res->var = 0; /* Ok */
  *(V *)((char *)res + 8) = r;
  /* the launcher's ring is Dynamic: a refusal is the machine out of memory,
   * or the launcher gone.  Neither is a reason to halt the machine: say so
   * through C's staged log and end; the launcher (if alive) hears this root
   * end as "dead actor" through its receiveFromRes. */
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
