/* Intent: Native QOS kernel process loader and storage syscall trampoline.
 * Exposes `Sys.placeImageAt`, `Sys.reservePid`, `Sys.bindStore`, `Sys.bindApp`,
 * `Sys.bindNs`, `Sys.init`, `Sys.images`, `Sys.arenaFree`, `fpr_proc_arena_init`,
 * and `qos_store_call`. Validates ABI/plane versions and SHA-256 digests before
 * allocating a buddy block, relocates the QAR2 image, enters `fpr_process_entry`
 * on the shared plane, and reclaims the block when the pid's last actor dies. */

#include "fpr.h"
#include "../qos/app_id.h"
#include "../qos/store_abi.h"
#include "../qos/native/shared_boot.h"

typedef qos_shared_boot_t shared_boot_t;

/* rv64 declares FPR_NATIVE_ABI; rv32 declares FPR_NATIVE_ABI + 500000000. */
#define QOS_NATIVE_ABI_ID ((uw)FPR_NATIVE_ABI + (sizeof(uw) == 4 ? 500000000u : 0u))

typedef struct {
  fpr_image_t im;     /* lo/hi: the whole buddy block; owner: this record */
  shared_boot_t sb;
  void *block;        /* what buddy_alloc returned */
  int ending;         /* taken by the one teardown */
  int placing;        /* pinned while launcher is inside placement/entry */
  uw store_url_len;
  char store_url[];   /* immutable app-scoped key, built at placement */
} proc_image_t;

extern V qos_net_owner_value(void);
extern V fpr_g_Sys_x2enextId_call1(V);
extern int fpr_wait_from_until_c(V me, V from, uint64_t deadline_ticks) __attribute__((weak));
extern int fpr_receive_from_status_c(V me, V from, V *message) __attribute__((weak));
void qosp_sha256_pair(const unsigned char *, uint64_t, const unsigned char *, uint64_t, unsigned char[32]);

#ifdef QOS_STORE_REPLY_TRACE
void qos_trace_request(V caller, V owner, V id);
void qos_trace_received(V owner, V caller, V id, uint64_t received);
#endif

static V g_store_actor;
static str_t *g_app_id;
static V g_ns;
static uw g_rpc_tid;
static uw g_rpc_var;
static fpr_plane_actors_t g_kernel_actors;
static fpr_plane_memory_t g_kernel_memory;
static int g_sched_ready;
static uw g_next_pid = 1;
static fpr_lock_t g_img_lock;

#ifdef QOS_STORE_WAIT_STATS
static uw store_wait_stats[2][3], store_parked_calls[2];
#endif
#ifdef QOS_PROCESS_TEST
static uw test_image_allocs;
static uw g_test_place_delay_us;
#endif

static const char *check_image(V qastr, V extv, V numsv, V shav, V relshav,
                               uw ext[6], uw nums[8]);
static proc_image_t *image_of_pid(uw pid);
static void image_quiet(uw pid);
static void shared_on_exit(void);
static fpr_grant_t loader_grow_memory(uw want_bytes);
static int store_poll(V me, V owner, V *message);
static sw store_refused(const char *why, char *out, uw outcap);
static V mkrpc(V a, V id, V until, V b, V c, V d);
static V mktup3v(V a, V b, V c);
static V refuse(const char *why);

/* ---- Public C API -------------------------------------------------------- */

void fpr_proc_arena_init(void) {
  /* Buddy is now initialized over heap+proc regions in fpr_rt_init; no-op kept
   * for boot protocol compatibility. */
}

/* Storage syscall channel passed to loaded processes: tag 2 append, tag 3 replay.
 * Scopes the key structurally to apps/<id>/<id>.kv from the caller's pid. */
sw qos_store_call(uw tag, const char *pay, uw plen, char *out, uw outcap) {
  V owner = g_store_actor;
  if (!owner) return -2; /* no disk */
  if (tag != 2 && tag != 3) return -3;
  if (plen > QOS_KV_PAYLOAD_MAX)
    return store_refused("storage: payload too large", out, outcap);
  fpr_lock(&g_img_lock);
  proc_image_t *pi = image_of_pid(fpr_current_pid());
  char url[9 + 2 * QOS_APP_ID_MAX];
  uw n = pi ? pi->store_url_len : 0;
  if (n > sizeof url) {
    fpr_unlock(&g_img_lock);
    return store_refused("storage: invalid app storage path", out, outcap);
  }
  if (pi) __builtin_memcpy(url, pi->store_url, n);
  fpr_unlock(&g_img_lock);
  if (!pi) return -2;
  V urlv = (V)fpr_mkstr((const uint8_t *)url, n);
  V payv = (V)fpr_mkstr((const uint8_t *)pay, plen);
  void *me = fpr_hart()->current;
  V id = fpr_g_Sys_x2enextId_call1(V_UNIT);
  uint64_t until = hal_mtime() / 10 + 10000000; /* same default as storage.fpr */
  V msg = mkrpc((V)me, id, TAG((sw)until), TAG((sw)tag), urlv, payv);
#ifdef QOS_STORE_REPLY_TRACE
  qos_trace_request((V)me, owner, id);
#endif
  if (!fpr_sent(fpr_send_as((uw)me, owner, msg)))
    return store_refused("storage: the storage actor refused the request", out, outcap);
#if QOS_STORE_WAIT_STATS
  uw *stats = store_wait_stats[tag - 2];
  int first_empty = 1, counted_park = 0;
  __atomic_fetch_add(&stats[0], 1, __ATOMIC_RELAXED);
#endif
  for (;;) {
    uint64_t now = hal_mtime() / 10;
    if (now >= until)
      return store_refused(tag == 2 ? "storage service: deadline exceeded (outcome unknown)" :
                           "storage service: deadline exceeded", out, outcap);
    V message;
    int poll_status = store_poll((V)me, owner, &message);
    if (poll_status <= 0) {
      if (poll_status == 0) {
        int waited = fpr_wait_from_until_c ? fpr_wait_from_until_c((V)me, owner, until * 10) : 0;
        if (waited) {
#if QOS_STORE_WAIT_STATS
          if (waited == 2 && !counted_park) {
            __atomic_fetch_add(&store_parked_calls[tag - 2], 1, __ATOMIC_RELAXED);
            counted_park = 1;
          }
#endif
          continue;
        }
#if QOS_STORE_WAIT_STATS
        if (first_empty) {
          __atomic_fetch_add(&stats[1], 1, __ATOMIC_RELAXED);
          first_empty = 0;
        }
        __atomic_fetch_add(&stats[2], 1, __ATOMIC_RELAXED);
#endif
        fpr_actor_sleep_us(until - now < 100 ? (uw)(until - now) : 100);
        continue;
      }
      return store_refused(tag == 2 ? "storage service: dead actor (outcome unknown)" :
                           "storage service: dead actor", out, outcap);
    }
#ifdef QOS_STORE_REPLY_TRACE
    uint64_t received = hal_mtime();
#endif
    if (ISINT(message) || TID(message) != T_TUP2) {
      fpr_arc_decref(message);
      return store_refused(tag == 2 ? "storage: invalid correlated reply (outcome unknown)" :
                           "storage: invalid correlated reply", out, outcap);
    }
    if (FPR_FLD(message, 0) != id) { fpr_arc_decref(message); continue; }
#ifdef QOS_STORE_REPLY_TRACE
    qos_trace_received(owner, (V)me, id, received);
#endif
    V r = FPR_FLD(message, 1);
    V payload = ISINT(r) || TID(r) != T_RESULT ? 0 : FPR_FLD(r, 0);
    if (payload && ((hdr_t *)r)->var != 0 && ISPTR(payload) && TID(payload) != T_STR)
      payload = FPR_FLD(payload, 2);
    if (!payload || ISINT(payload) || TID(payload) != T_STR) {
      fpr_arc_decref(message);
      return store_refused(tag == 2 ? "storage: invalid reply value (outcome unknown)" :
                           "storage: invalid reply value", out, outcap);
    }
    hdr_t *h = (hdr_t *)r;
    str_t *s = (str_t *)payload;
    if (h->var == 0 && s->len > outcap) {
      uw need = s->len;
      fpr_arc_decref(message);
      if (need > QOS_KV_REPLY_MAX)
        return store_refused("storage: reply exceeds the " QOS_KV_REPLY_LIMIT_TEXT " limit", out, outcap);
      sw a = (sw)qos_store_answer_need((unsigned long)need, out, (unsigned long)outcap);
      return a == QOS_SYS_ENEED ? a : store_refused("storage: reply larger than the buffer", out, outcap);
    }
    uw cp = s->len < outcap ? s->len : outcap;
    for (uw i = 0; i < cp; i++) out[i] = (char)s->bytes[i];
    if (cp < outcap) out[cp] = 0;
    sw status = h->var == 0 ? (sw)cp : -1;
    fpr_arc_decref(message);
    return status;
  }
}

/* ---- Sys.* FP-RISC primitives -------------------------------------------- */

/* Sys.placeImageAt qa [IMAGE,RELOC,IMPORT extents] [LOAD nums] caps pid (sha,relsha)
 * -> (2, pid description, root actor), or (0, refusal, 0). */
static V g_sys_place_image_at(V qastr, V extv, V numsv, V capsv, V pidv, V digests) {
  if (ISINT(digests) || TID(digests) != T_TUP2) fpr_cpanic("Sys.placeImageAt: digests must be a pair");
  V shav = *(V *)((char *)digests + 8), relshav = *(V *)((char *)digests + 8 + sizeof(V));
  if (ISINT(capsv) || TID(capsv) != T_STR) fpr_cpanic("Sys.placeImageAt: caps must be a String");
  if (!ISINT(pidv) || UNTAG(pidv) < 0) fpr_cpanic("Sys.placeImageAt: pid must be an Int");
  uw ext[6], nums[8];
  const char *invalid = check_image(qastr, extv, numsv, shav, relshav, ext, nums);
  if (invalid) return refuse(invalid);
  str_t *qa = (str_t *)qastr;
  uw ioff = ext[0], ilen = ext[1], roff = ext[2], rlen = ext[3];
  uw memsz = nums[4];
  uw idlen = g_app_id ? g_app_id->len : 0;
  if (idlen) {
    const char *bad = qos_app_id_invalid(g_app_id->bytes, idlen);
    if (bad) return refuse(bad);
  }
  char store_url[9 + 2 * QOS_APP_ID_MAX];
  uw store_url_len = 9 + 2 * idlen;
  __builtin_memcpy(store_url, "apps/", 5);
  if (idlen) __builtin_memcpy(store_url + 5, g_app_id->bytes, idlen);
  store_url[5 + idlen] = '/';
  if (idlen) __builtin_memcpy(store_url + 6 + idlen, store_url + 5, idlen);
  __builtin_memcpy(store_url + 6 + 2 * idlen, ".kv", 3);
  uw head = (sizeof(proc_image_t) + store_url_len + 15) & ~(uw)15;
  if (head > ~(uw)0 - 4096 || memsz > ~(uw)0 - head - 4096)
    return refuse("native image memory size out of range");
#ifdef QOS_PROCESS_TEST
  test_image_allocs++;
#endif

  void *blk = buddy_alloc(head + 4096 + memsz);
  if (!blk) return refuse("no memory for the image");
  proc_image_t *pi = (proc_image_t *)blk;
  unsigned char *img = (unsigned char *)(((uw)blk + head + 4095) & ~(uw)4095);
  fpr_qaimg_t q = {(uw)img, nums[1], nums[2], nums[3], memsz};
  fpr_elf_load_t r = fpr_qaimg_place(&q, qa->bytes + ioff, ilen, img, memsz);
  const char *bad = r.ok ? fpr_qaimg_relocate(img, ilen, qa->bytes + roff, rlen) : r.err;
  if (bad) {
    buddy_free(blk);
    return refuse(bad);
  }
  fpr_code_publish();

  if (!g_sched_ready) {
    fpr_plane_export(&g_kernel_actors, &g_kernel_memory);
    g_sched_ready = 1;
  }
  uw pid = UNTAG(pidv) ? (uw)UNTAG(pidv) : __atomic_fetch_add(&g_next_pid, 1, __ATOMIC_RELAXED);
  pi->im.lo = (char *)blk - sizeof(uw);
  pi->im.hi = (char *)blk + buddy_block_usable_size(blk);
  pi->im.pid = pid;
  pi->im.owner = pi;
  pi->block = blk;
  pi->ending = 0;
  pi->placing = 1;
  pi->store_url_len = store_url_len;
  __builtin_memcpy(pi->store_url, store_url, store_url_len);
  pi->sb.actors = &g_kernel_actors;
  pi->sb.memory = &g_kernel_memory;
  pi->sb.refused = 0;
  pi->sb.reply = fpr_hart()->current;
  pi->sb.pid = pid;
  pi->sb.on_exit = shared_on_exit;
  pi->sb.root = 0;
  pi->sb.ns = (void *)g_ns;
  pi->sb.net_abi = QOS_NET_BOOT_ABI;
  pi->sb.net_owner = qos_net_owner_value;
  if (!fpr_pid_quiet) fpr_pid_quiet = image_quiet;
  fpr_image_add(&pi->im);

  str_t *cs = (str_t *)capsv;
  V (*entry)(void *, uw, fpr_grant_t (*)(uw), const unsigned char *, uw,
             sw (*)(uw, const char *, uw, char *, uw), void *) =
      (V (*)(void *, uw, fpr_grant_t (*)(uw), const unsigned char *, uw,
             sw (*)(uw, const char *, uw, char *, uw), void *))r.entry;
  entry(r.image_end, 0, loader_grow_memory, cs->bytes, cs->len, qos_store_call, &pi->sb);
#ifdef QOS_PROCESS_TEST
  if (g_test_place_delay_us) fpr_actor_sleep_us(g_test_place_delay_us);
#endif
  V root = pi->sb.root ? (V)pi->sb.root : TAG(0);
  const char *refused = pi->sb.refused;
  V refusal = refused ? refuse(refused) : 0; /* copy out before image can be freed */
  fpr_lock(&g_img_lock);
  pi->placing = 0;
  fpr_unlock(&g_img_lock);
  image_quiet(pid);
  if (refusal) return refusal;

  char pm[32];
  uw pn = 0;
  const char *pp = "pid ";
  for (const char *c = pp; *c; c++) pm[pn++] = *c;
  {
    uw v = pid, st = pn;
    do { pm[pn++] = (char)('0' + v % 10); v /= 10; } while (v);
    for (uw i = 0; i < (pn - st) / 2; i++) {
      char t = pm[st + i]; pm[st + i] = pm[pn - 1 - i]; pm[pn - 1 - i] = t;
    }
  }
  return mktup3v(TAG(2), (V)fpr_mkstr((const uint8_t *)pm, pn), root);
}
FPR_FN(fpr_g_Sys_x2eplaceImageAt, g_sys_place_image_at, 6);

static V g_sys_reserve_pid(V d) { (void)d; return TAG((sw)__atomic_fetch_add(&g_next_pid, 1, __ATOMIC_RELAXED)); }
FPR_FN(fpr_g_Sys_x2ereservePid, g_sys_reserve_pid, 1);

static V g_sys_bind_store(V a, V rpc_proto) {
  if (!ISPTR(rpc_proto) || ((hdr_t *)rpc_proto)->var != 1)
    fpr_cpanic("Sys.bindStore: expected TimedRpc prototype");
  hdr_t *p = (hdr_t *)rpc_proto;
  g_rpc_tid = p->tid;
  g_rpc_var = p->var;
  g_store_actor = a;
  return V_UNIT;
}
static V g_sys_bind_app(V idv) {
  if (ISINT(idv) || TID(idv) != T_STR) fpr_cpanic("Sys.bindApp: id must be a String");
  g_app_id = (str_t *)idv;
  return V_UNIT;
}
static V g_sys_bind_ns(V a) { g_ns = a; return V_UNIT; }
FPR_FN(fpr_g_Sys_x2ebindStore, g_sys_bind_store, 2);
FPR_FN(fpr_g_Sys_x2ebindApp, g_sys_bind_app, 1);
FPR_FN(fpr_g_Sys_x2ebindNs, g_sys_bind_ns, 1);

static V g_sys_init(V d) { (void)d; fpr_proc_arena_init(); return V_UNIT; }
static V g_sys_images(V d) { (void)d; return TAG((sw)fpr_image_count()); }
static V g_sys_arena_free(V d) { (void)d; return TAG((sw)buddy_free_bytes()); }
FPR_FN(fpr_g_Sys_x2einit, g_sys_init, 1);
FPR_FN(fpr_g_Sys_x2eimages, g_sys_images, 1);
FPR_FN(fpr_g_Sys_x2earenaFree, g_sys_arena_free, 1);

#ifdef QOS_STORE_WAIT_STATS
static V store_wait_stat(V index) {
  uw i = (uw)UNTAG(index);
  if (i == 6 || i == 7) return TAG(__atomic_load_n(&store_parked_calls[i - 6], __ATOMIC_RELAXED));
  if (i >= 6) fpr_cpanic("invalid store wait counter");
  return TAG(__atomic_load_n(&store_wait_stats[i / 3][i % 3], __ATOMIC_RELAXED));
}
FPR_FN(fpr_g_Sys_x2estoreWaitStat, store_wait_stat, 1);
#endif

#ifdef QOS_PROCESS_TEST
static V g_sys_test_fill_from(V target, V sender, V count) {
  sw n = UNTAG(count);
  for (sw i = 0; i < n; i++)
    if (!fpr_sent(fpr_send_as((uw)sender, target, TAG(i))))
      fpr_cpanic("process test: channel refused before its capacity");
  return fpr_send_as((uw)sender, target, TAG(n));
}
static V g_test_place_delay(V us) { g_test_place_delay_us = (uw)UNTAG(us); return V_UNIT; }
static V g_test_image_allocs(V unit) { (void)unit; return TAG(test_image_allocs); }
FPR_FN(fpr_g_Sys_x2etestFillFrom, g_sys_test_fill_from, 3);
FPR_FN(fpr_g_Sys_x2etestPlaceDelay, g_test_place_delay, 1);
FPR_FN(fpr_g_Sys_x2etestImageAllocs, g_test_image_allocs, 1);
#endif

/* ---- Helpers ---- */

static int digest_is(V wantv, const unsigned char *a, uw an, const unsigned char *b, uw bn) {
  if (ISINT(wantv) || TID(wantv) != T_STR) fpr_cpanic("native image digest must be a String");
  str_t *want = (str_t *)wantv;
  if (want->len != 64) return 0;
  unsigned char digest[32];
  qosp_sha256_pair(a, an, b, bn, digest);
  static const char hex[] = "0123456789abcdef";
  for (uw i = 0; i < 32; i++)
    if (want->bytes[2*i] != hex[digest[i] >> 4] || want->bytes[2*i+1] != hex[digest[i] & 15]) return 0;
  return 1;
}

static const char *check_image(V qastr, V extv, V numsv, V shav, V relshav,
                               uw ext[6], uw nums[8]) {
  if (ISINT(qastr) || TID(qastr) != T_STR) fpr_cpanic("native image archive must be a String");
  if (!fpr_list_ints(extv, ext, 6))
    return "native image extents must cover IMAGE, RELOC and IMPORT";
  if (!fpr_list_ints(numsv, nums, 8))
    return "native runtime ABI missing: rebuild the process with sol tools/build-process-app.sol";
  if (nums[5] != QOS_NATIVE_ABI_ID)
    return "native runtime ABI mismatch: rebuild the process with sol tools/build-process-app.sol";
  if (nums[6] == (uw)-1 || nums[7] == (uw)-1)
    return "plane contract versions missing: rebuild the process with sol tools/build-process-app.sol";
  if (nums[6] != FPR_PLANE_ACTORS_ABI)
    return "plane actors ABI mismatch: rebuild the process with sol tools/build-process-app.sol";
  if (nums[7] != FPR_PLANE_MEMORY_ABI)
    return "plane memory ABI mismatch: rebuild the process with sol tools/build-process-app.sol";
  str_t *qa = (str_t *)qastr;
  for (uw i = 0; i < 6; i += 2)
    if (ext[i] > qa->len || ext[i+1] > qa->len - ext[i]) return "native image section outside archive";
  if (nums[0] != 0)
    return "not a relocatable image (linked for a fixed slot): rebuild it with sol tools/build-process-app.sol";
  if (!nums[4] || ext[1] > nums[4] || nums[2] > ext[1] || nums[1] >= nums[2] || nums[3] > nums[4])
    return "native image LOAD spans inconsistent";
  if (!digest_is(shav, qa->bytes + ext[0], ext[1], 0, 0))
    return "IMAGE sha256 mismatch (corrupt archive or missing digest)";
  if (!digest_is(relshav, qa->bytes + ext[2], ext[3], qa->bytes + ext[4], ext[5]))
    return "RELOC sha256 mismatch (corrupt archive or missing digest)";
  if (ext[5]) return "native process IMPORT is unsupported: rebuild a self-contained process";
  return 0;
}

static proc_image_t *image_of_pid(uw pid) {
  fpr_image_t *im = fpr_image_of_pid(pid);
  return im ? (proc_image_t *)im->owner : 0;
}

static void image_quiet(uw pid) {
  fpr_lock(&g_img_lock);
  proc_image_t *pi = image_of_pid(pid);
  if (!pi || pi->ending || pi->placing || fpr_pid_has_live(pid)) { fpr_unlock(&g_img_lock); return; }
  pi->ending = 1;
  fpr_image_remove(&pi->im);
  fpr_unlock(&g_img_lock);
  void *blk = pi->block;
#ifdef QOS_PROCESS_TEST
  for (uw i = 0; i < sizeof(proc_image_t); i++) ((volatile unsigned char *)pi)[i] = 0xA5;
#endif
  buddy_free(blk);
}

static void shared_on_exit(void) {}

static fpr_grant_t loader_grow_memory(uw want_bytes) {
  fpr_grant_t g = {0, 0};
  void *p = buddy_alloc(want_bytes);
  if (p) {
    g.ptr = p;
    g.size = buddy_block_usable_size(p);
  }
  return g;
}

static int store_poll(V me, V owner, V *message) {
  if (fpr_receive_from_status_c) return fpr_receive_from_status_c(me, owner, message);
  V result = fpr_receive_from_now_c(me, owner);
  if (((hdr_t *)result)->var == 0) {
    *message = FPR_FLD(result, 0);
    return 1;
  }
  str_t *why = (str_t *)FPR_FLD(result, 0);
  return why->len == 5 && why->bytes[0] == 'e' && why->bytes[1] == 'm' &&
         why->bytes[2] == 'p' && why->bytes[3] == 't' && why->bytes[4] == 'y' ? 0 : -1;
}

static sw store_refused(const char *why, char *out, uw outcap) {
  uw k = 0;
  while (why[k] && k < outcap) { out[k] = why[k]; k++; }
  if (k < outcap) out[k] = 0;
  return -1;
}

static V mkrpc(V a, V id, V until, V b, V c, V d) {
  if (!g_rpc_tid) fpr_cpanic("store call before bindStore prototype");
  hdr_t *t = (hdr_t *)fpr_alloc(8 + 6 * sizeof(uw));
  t->tid = g_rpc_tid;
  t->var = g_rpc_var;
  V *f = (V *)((char *)t + 8);
  f[0] = a; f[1] = id; f[2] = until; f[3] = b; f[4] = c; f[5] = d;
  return (V)t;
}

static V mktup3v(V a, V b, V c) {
  hdr_t *t = (hdr_t *)fpr_alloc(8 + 3 * sizeof(uw));
  t->tid = T_TUP3;
  t->var = 0;
  *(V *)((char *)t + 8) = a;
  *(V *)((char *)t + 8 + sizeof(uw)) = b;
  *(V *)((char *)t + 8 + 2 * sizeof(uw)) = c;
  return (V)t;
}

static V refuse(const char *why) {
  uw n = 0;
  while (why[n]) n++;
  return mktup3v(TAG(0), (V)fpr_mkstr((const uint8_t *)why, n), TAG(0));
}
