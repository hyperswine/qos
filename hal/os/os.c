/* os.c -- the hosted primitives a server program calls (Os.*, and the Sys.*
 * a hosted machine adds), for a QOS kernel image whose program is that
 * server.
 *
 * Intent:
 *   std/live, std/http, std/tcp, std/store and the rest of the server
 *   libraries were written against a hosted machine: descriptors, files,
 *   listeners. QOS Native has none of that as primitives, so such a program
 *   does not link. This file supplies exactly the primitives those libraries
 *   use, with the hosted machine's behaviour (machine/posix/os_*.c in the
 *   FP-RISC tree is the reference, down to the "again" a read answers when
 *   nothing has come), so the same program source runs here.
 *
 *   Files are hal/os/ramfs.c: in memory, gone at power off.
 *   Connections are whatever implements hal/os/osnet.h on the board.
 *
 * What a board without these has no way to do answers an Err that says so
 * (Os.run, Os.exec, Os.connect): nothing here pretends to succeed.
 *
 * Readiness: a board built with OS_WATCHER has the descriptor watcher
 * (below, at Os.watch*), so an actor waiting for a connection or a request
 * sleeps in its mailbox and is woken the moment the stack has something.
 * Without it Os.watchOpen answers an Err and std/poller asks Os.poll on a
 * timer, which costs up to 5 ms a wait.
 *
 * Descriptors are small numbers from one table, reused lowest first as on
 * POSIX. 0, 1 and 2 are never given out. One hart: no locking. */
#include "fpr.h"
#include "ramfs.h"
#ifdef OS_KERNEL_LOCK
/* More than one hart runs the program (hal/esp32p4, P4_NETWORK=smp), and
 * nothing below was written for that: descriptors, files, the watcher and
 * the network stack under them are one state. So every primitive here is
 * entered through the board's one kernel lock. FPR_FN is the runtime's own
 * (fpr.h) with the call wrapped; a primitive bound under two names gets a
 * wrapper for each. */
void os_kernel_enter(void);
void os_kernel_leave(void);
#define OS_LOCKED_1(w, f) static V w(V a) { os_kernel_enter(); V r = f(a); os_kernel_leave(); return r; }
#define OS_LOCKED_2(w, f) static V w(V a, V b) { os_kernel_enter(); V r = f(a, b); os_kernel_leave(); return r; }
#define OS_LOCKED_3(w, f) static V w(V a, V b, V c) { os_kernel_enter(); V r = f(a, b, c); os_kernel_leave(); return r; }
#define OS_LOCKED_4(w, f) static V w(V a, V b, V c, V d) { os_kernel_enter(); V r = f(a, b, c, d); os_kernel_leave(); return r; }
#define OS_LOCKED_5(w, f) static V w(V a, V b, V c, V d, V e) { os_kernel_enter(); V r = f(a, b, c, d, e); os_kernel_leave(); return r; }
#undef FPR_FN
#define FPR_FN(sym, cfn, ar) \
  OS_LOCKED_##ar(sym##_locked, cfn) \
  const pap0_t sym = {T_PAP, 0, (uw)(uintptr_t)(sym##_locked), (ar), 0}; \
  FPR_FN_CALL_##ar(sym, sym##_locked)
#endif
#ifdef P4_PERSIST
#include "../esp32p4/store.h"
static int checkpoint(int r) { return r < 0 ? r : p4_save(); }
#else
static int checkpoint(int r) { return r; }
#endif
#include "osnet.h"
#ifdef P4_NET_CORE
#include "../esp32p4/socket-client.h"
#endif

void *buddy_alloc(uw bytes);
void *buddy_realloc(void *p, uw bytes);
void buddy_free(void *p);

/* ---- values -------------------------------------------------------------- */
static uw text_len(const char *s) { uw n = 0; while (s[n]) n++; return n; }
static V str(const char *s, uw n) { return (V)fpr_mkstr((const uint8_t *)s, n); }
/* a String of n bytes for the caller to fill */
static str_t *blank(uw n) {
  str_t *s = (str_t *)fpr_alloc((V)(sizeof(str_t) + n));
  s->tid = T_STR;
  s->var = 0;
  s->len = n;
  return s;
}
static V cell(uint32_t tid, uint32_t var, int n, const V *f) {
  V c = fpr_alloc((V)(8 + (uw)n * sizeof(uw)));
  ((hdr_t *)c)->tid = tid;
  ((hdr_t *)c)->var = var;
  for (int i = 0; i < n; i++) ((V *)((char *)c + 8))[i] = f[i];
  return c;
}
static V ok(V v) { return cell(T_RESULT, 0, 1, &v); }
static V err(const char *what) { V m = str(what, text_len(what)); return cell(T_RESULT, 1, 1, &m); }
static V cons(V h, V t) { V f[2] = {h, t}; return cell(T_LIST, 1, 2, f); }
static V unit_or(int r) { return r < 0 ? err(rf_error(r)) : ok(V_UNIT); }
static const str_t *want_str(V v, const char *who) {
  if (!ISPTR(v) || TID(v) != T_STR) fpr_cpanic(who);
  return (const str_t *)v;
}
/* A non-negative count as an Int. One too big for an immediate (the epoch
 * in seconds, on a 32-bit machine) is a one-limb big integer. */
static V count(uint64_t n) {
  if (n < ((uint64_t)1 << (sizeof(uw) * 8 - 2))) return TAG((sw)n);
  bigint_t *b = (bigint_t *)fpr_alloc((V)(sizeof(bigint_t) + sizeof(uint64_t)));
  b->tid = T_BIGINT;
  b->var = 0;
  b->len = 1;
  b->limbs[0] = n;
  return (V)b;
}
/* A path as C text, in memory the caller gives back. */
/* Files the build put in the image (tools/build-spectre-spu.sol SEED): a
 * table of {path, first byte, one past the last}, ended by a null path.
 * They are written into the RAM file system before the program's first
 * file call, which is how a board with no disk starts with a store. */
typedef struct { const char *path; const uint8_t *from, *end; } seed_t;
extern const seed_t os_seed_files[];
static uint32_t seconds_now(void);

static void seed_fail(const char *path, int why) {
  static const char said[] = "server: cannot place the seed file ";
  for (const char *p = said; *p; p++) hal_putc(*p);
  for (const char *p = path; *p; p++) hal_putc(*p);
  hal_putc(':'); hal_putc(' ');
  for (const char *p = rf_error(why); *p; p++) hal_putc(*p);
  hal_putc('\n');
  fpr_cpanic("server: a seed file could not be placed");
}

static void boot(void) {
  static int done;
  if (done) return;
  done = 1;
  rf_clock(seconds_now);
#ifdef P4_PERSIST
  int mounted = p4_mount();
  if (mounted < 0) fpr_cpanic("P4: cannot mount persistent files");
  if (mounted) return;
#endif
  for (const seed_t *s = os_seed_files; s->path; s++) {
    /* the folders on the way, then the file */
    char dir[256];
    uint32_t n = 0;
    for (const char *p = s->path; *p; p++, n++) {
      if (n + 1 >= sizeof dir) seed_fail(s->path, RF_EINVAL);
      if (*p == '/' && n) {
        dir[n] = 0;
        int r = rf_mkdir(dir);
        if (r < 0 && r != RF_EEXIST) seed_fail(s->path, r);
      }
      dir[n] = *p;
    }
    int h = rf_open(s->path, "w");
    if (h < 0) seed_fail(s->path, h);
    int r = rf_write(h, s->from, (uint32_t)(s->end - s->from));
    rf_close(h);
    if (r < 0) seed_fail(s->path, r);
  }
}

static int is_random(const char *path) {
  static const char name[] = "/dev/urandom";
  uint32_t i = 0;
  while (name[i] && path[i] == name[i]) i++;
  return !name[i] && !path[i];
}

static char *path_of(V v, const char *who) {
  boot();
  const str_t *s = want_str(v, who);
  char *c = buddy_alloc(s->len + 1);
  if (!c) fpr_cpanic("Os: no memory for a path");
  for (uw i = 0; i < s->len; i++) c[i] = (char)s->bytes[i];
  c[s->len] = 0;
  return c;
}

#ifdef OS_TRACE
/* free memory in KiB after a letter: where a traced build's memory goes */
static void mark_free(char c) {
  uw k = buddy_free_bytes() / 1024;
  char d[12]; int n = 0;
  do { d[n++] = (char)('0' + k % 10); k /= 10; } while (k);
  hal_putc(c);
  while (n) hal_putc(d[--n]);
  hal_putc(10);
}
#define MARK(c) mark_free(c)
#else
#define MARK(c) ((void)0)
#endif
/* ---- descriptors --------------------------------------------------------- */
enum { NONE = 0, FILE_FD = 1, LISTENER = 2, CONN = 3, RANDOM = 4 };
typedef struct { uint8_t kind; int32_t id; } fd_t; /* id: ramfs handle, port, connection */
static fd_t *fds;
static uint32_t fd_cap;
#define FIRST_FD 3

static int fd_new(uint8_t kind, int32_t id) {
  uint32_t i = FIRST_FD;
  while (i < fd_cap && fds[i].kind) i++;
  if (i >= fd_cap) {
    uint32_t cap = fd_cap ? fd_cap * 2 : 16;
    fd_t *grown = fds ? buddy_realloc(fds, cap * sizeof *grown) : buddy_alloc(cap * sizeof *grown);
    if (!grown) return -1;
    for (uint32_t k = fd_cap; k < cap; k++) grown[k].kind = NONE;
    fds = grown;
    fd_cap = cap;
  }
  fds[i] = (fd_t){kind, id};
  return (int)i;
}
static fd_t *fd_of(V v) {
  if (!ISINT(v)) fpr_cpanic("Os: a descriptor is not an Int");
  sw n = UNTAG(v);
  return n >= FIRST_FD && (uw)n < fd_cap && fds[n].kind ? &fds[n] : 0;
}
static int fd_readable(const fd_t *f) {
  if (!f) return 1; /* a bad descriptor counts as ready: the read says why */
  if (f->kind == LISTENER) return osnet_waiting((uint16_t)f->id);
  if (f->kind == CONN) return osnet_readable(f->id);
  return 1;
}

/* ---- files --------------------------------------------------------------- */
/* A whole file as a String (the String is the read buffer: one copy), or
 * the negative reason in *why. */
static V whole_file(V pathv, const char *who, int *why) {
  char *path = path_of(pathv, who);
  int h = rf_open(path, "r");
  buddy_free(path);
  *why = h < 0 ? h : 0;
  if (h < 0) return 0;
  uint32_t size = 0;
  rf_size(h, &size);
  str_t *s = blank(size);
  int r = rf_read(h, s->bytes, size);
  rf_close(h);
  *why = r < 0 ? r : 0;
  return (V)s;
}
static V h_read_file(V pathv) { MARK('R');
  int why;
  V s = whole_file(pathv, "Os.readFile: the path is not a String", &why);
  return why ? err(rf_error(why)) : ok(s);
}
FPR_FN(fpr_g_Os_x2ereadFile, h_read_file, 1);

/* The prelude's file calls, with the hosted machine's answers
 * (machine/posix/base_file.c). */
static V h_file_read(V pathv) {
  int why;
  V s = whole_file(pathv, "fileRead: the path is not a String", &why);
  if (why) fpr_cpanic("fileRead: open failed");
  return s;
}
FPR_FN(fpr_g_fileRead, h_file_read, 1);
static V h_file_read_if_present(V pathv) { MARK('I');
  int why;
  V s = whole_file(pathv, "fileReadIfPresent: the path is not a String", &why);
  if (why == RF_ENOENT || why == RF_ENOTDIR) return ok(V_NONE);
  if (why) return err(rf_error(why));
  return ok(cell(T_OPTION, 1, 1, &s));
}
FPR_FN(fpr_g_fileReadIfPresent, h_file_read_if_present, 1);
static V file_put(V pathv, V datav, const char *mode, const char *who) {
  const str_t *d = want_str(datav, who);
  char *path = path_of(pathv, who);
  int h = rf_open(path, mode);
  buddy_free(path);
  if (h < 0) return err(rf_error(h));
  int r = d->len > 0x7fffffffu ? RF_EINVAL : rf_write(h, d->bytes, (uint32_t)d->len);
  rf_close(h);
  r = checkpoint(r);
  return r < 0 ? err(rf_error(r)) : fpr_mkresult(0, "");
}
static V h_file_write(V p, V d) { return file_put(p, d, "w", "fileWrite: expected Strings"); }
static V h_file_append(V p, V d) { return file_put(p, d, "a", "fileAppend: expected Strings"); }
FPR_FN(fpr_g_fileWrite, h_file_write, 2);
FPR_FN(fpr_g_fileAppend, h_file_append, 2);
static V h_file_exists(V pathv) { MARK('E');
  char *path = path_of(pathv, "fileExists: the path is not a String");
  int kind; uint32_t size, mtime;
  int r = rf_stat(path, &kind, &size, &mtime);
  buddy_free(path);
  return r == 0 ? V_TRUE : V_FALSE;
}
FPR_FN(fpr_g_fileExists, h_file_exists, 1);

typedef struct { V *names; uint32_t n, cap; int failed; } listing;
static void list_one(void *ctx, const char *name, uint32_t len) {
  listing *l = ctx;
  if (l->failed) return;
  if (l->n == l->cap) {
    uint32_t cap = l->cap ? l->cap * 2 : 32;
    V *grown = l->names ? buddy_realloc(l->names, cap * sizeof *grown) : buddy_alloc(cap * sizeof *grown);
    if (!grown) { l->failed = 1; return; }
    l->names = grown;
    l->cap = cap;
  }
  l->names[l->n++] = str(name, len);
}
static V h_list_dir(V pathv) { MARK('D');
  char *path = path_of(pathv, "Os.listDir: the path is not a String");
  listing l = {0, 0, 0, 0};
  int r = rf_list(path, list_one, &l);
  buddy_free(path);
  V out = V_NIL;
  if (r == 0 && !l.failed)
    for (uint32_t i = l.n; i-- > 0;) out = cons(l.names[i], out);
  if (l.names) buddy_free(l.names);
  return r < 0 ? err(rf_error(r)) : l.failed ? err(rf_error(RF_ENOMEM)) : ok(out);
}
FPR_FN(fpr_g_Os_x2elistDir, h_list_dir, 1);

static V h_stat(V pathv) { MARK('S');
  char *path = path_of(pathv, "Os.stat: the path is not a String");
  int kind; uint32_t size, mtime;
  int r = rf_stat(path, &kind, &size, &mtime);
  buddy_free(path);
  if (r < 0) return err(rf_error(r));
  V f[3] = {TAG(kind), count(size), count(mtime)};
  return ok(cell(T_TUP3, 0, 3, f));
}
FPR_FN(fpr_g_Os_x2estat, h_stat, 1);

static V h_mkdir(V pathv) { MARK('M');
  char *path = path_of(pathv, "Os.mkdir: the path is not a String");
  int r = rf_mkdir(path);
  buddy_free(path);
  return unit_or(checkpoint(r));
}
FPR_FN(fpr_g_Os_x2emkdir, h_mkdir, 1);

static V h_remove(V pathv) {
  char *path = path_of(pathv, "Os.remove: the path is not a String");
  int r = rf_remove(path);
  buddy_free(path);
  return unit_or(checkpoint(r));
}
FPR_FN(fpr_g_Os_x2eremove, h_remove, 1);

static V h_rename(V fromv, V tov) {
  char *from = path_of(fromv, "Os.rename: the path is not a String");
  char *to = path_of(tov, "Os.rename: the path is not a String");
  int r = rf_rename(from, to);
  buddy_free(from);
  buddy_free(to);
  return unit_or(checkpoint(r));
}
FPR_FN(fpr_g_Os_x2erename, h_rename, 2);

static V h_cwd(V u) { (void)u; return str("/", 1); }
FPR_FN(fpr_g_Os_x2ecwd, h_cwd, 1);

static V h_open(V pathv, V modev) { MARK('O');
  char *path = path_of(pathv, "Os.open: the path is not a String");
  char *mode = path_of(modev, "Os.open: the mode is not a String");
  if (is_random(path)) {
    /* the one device: random bytes, when the carrier has entropy to give */
    int readable = mode[0] == 'r' && !mode[1];
    buddy_free(path);
    buddy_free(mode);
    if (!readable) return err(rf_error(RF_EACCES));
    uint8_t probe;
    if (!osnet_random(&probe, 1)) return err("no entropy yet: this board has no noise source and takes its seed from the host that carries its network");
    int fd = fd_new(RANDOM, 0);
    return fd < 0 ? err(rf_error(RF_ENOMEM)) : ok(TAG(fd));
  }
  int h = rf_open(path, mode);
  int bad_mode = h == RF_EINVAL && !(mode[0] == 'r' || mode[0] == 'w' || mode[0] == 'a' || mode[0] == 'x');
  buddy_free(path);
  buddy_free(mode);
  if (bad_mode) return err("mode must be \"r\", \"w\", \"a\", \"rw\" or \"x\"");
  if (h < 0) return err(rf_error(h));
  int fd = fd_new(FILE_FD, h);
  if (fd < 0) { rf_close(h); return err(rf_error(RF_ENOMEM)); }
  return ok(TAG(fd));
}
FPR_FN(fpr_g_Os_x2eopen, h_open, 2);

static V h_seek(V fdv, V atv) {
  fd_t *f = fd_of(fdv);
  if (!f || f->kind != FILE_FD) return err(f ? "Illegal seek" : rf_error(RF_EBADF));
  if (!ISINT(atv) || UNTAG(atv) < 0) return err(rf_error(RF_EINVAL));
  int r = rf_seek(f->id, (uint32_t)UNTAG(atv));
  return r < 0 ? err(rf_error(r)) : ok(TAG(r));
}
FPR_FN(fpr_g_Os_x2eseek, h_seek, 2);

/* Persistent builds flush writable handles on sync and close. */
static V h_sync(V fdv) {
  fd_t *f = fd_of(fdv);
#ifdef P4_PERSIST
  if (f && f->kind == FILE_FD) return unit_or(rf_checkpoint(f->id));
#endif
  return f ? ok(V_UNIT) : err(rf_error(RF_EBADF));
}
FPR_FN(fpr_g_Os_x2esync, h_sync, 1);

/* ---- reading, writing, closing ------------------------------------------- */
static V h_read(V fdv, V nv) {
  fd_t *f = fd_of(fdv);
  sw n = ISINT(nv) ? UNTAG(nv) : 0;
  if (!f) return err(rf_error(RF_EBADF));
  if (n <= 0) return ok(str("", 0));
  if (f->kind == FILE_FD) {
    uint32_t size = 0;
    rf_size(f->id, &size);
    /* no more than the file holds: a reader asking for 64 KiB of a small
     * file gets a small String */
    uw room = (uw)n < (uw)size ? (uw)n : (uw)size;
    uint8_t *tmp = room ? buddy_alloc(room) : 0;
    if (room && !tmp) return err(rf_error(RF_ENOMEM));
    int r = rf_read(f->id, tmp, (uint32_t)room);
    V out = r < 0 ? err(rf_error(r)) : ok(str((const char *)tmp, (uw)r));
    if (tmp) buddy_free(tmp);
    return out;
  }
  uint8_t chunk[1024];
  uw want = (uw)n < sizeof chunk ? (uw)n : sizeof chunk;
  if (f->kind == RANDOM) return osnet_random(chunk, (uint32_t)want) ? ok(str((const char *)chunk, want)) : err("no entropy");
  if (f->kind != CONN) return err("Socket is not connected");
  int r = osnet_read(f->id, chunk, (uint32_t)want);
  if (r == 0) return err("again");
  MARK(r < 0 ? 'z' : 'r');
  /* the end of a stream reads as "", as read(2) returning 0 does */
  return ok(str((const char *)chunk, r < 0 ? 0 : (uw)r));
}
FPR_FN(fpr_g_Os_x2eread, h_read, 2);

static V h_write(V fdv, V datav) {
  fd_t *f = fd_of(fdv);
  const str_t *d = want_str(datav, "Os.write: the data is not a String");
  if (!f) {
    /* 1 and 2 are the console, as on a hosted machine */
    if (ISINT(fdv) && (UNTAG(fdv) == 1 || UNTAG(fdv) == 2)) { hal_console_bytes((const char *)d->bytes, d->len); return ok(TAG((sw)d->len)); }
    return err(rf_error(RF_EBADF));
  }
  if (f->kind == FILE_FD) {
    if (d->len > 0x7fffffffu) return err(rf_error(RF_EINVAL));
    int r = rf_write(f->id, d->bytes, (uint32_t)d->len);
    return r < 0 ? err(rf_error(r)) : ok(TAG(r));
  }
  if (f->kind != CONN) return err("Socket is not connected");
  if (!d->len) return ok(TAG(0));
  int r = osnet_write(f->id, d->bytes, d->len > 0x7fffffffu ? 0x7fffffffu : (uint32_t)d->len);
#ifdef OS_TRACE
  { static int last = 12345; if (r != last) { last = r; hal_putc('w'); hal_putc(r < 0 ? '-' : r == 0 ? '0' : '+'); hal_putc('a' + (osnet_trace() & 15)); hal_putc(10); } }
#endif
  return r < 0 ? err("Broken pipe") : r == 0 ? err("again") : ok(TAG(r));
}
FPR_FN(fpr_g_Os_x2ewrite, h_write, 2);

static V h_close(V fdv) {
  fd_t *f = fd_of(fdv);
  if (!f) return err(rf_error(RF_EBADF));
  int result = 0;
  if (f->kind == FILE_FD) {
#ifdef P4_PERSIST
    result = rf_checkpoint(f->id);
#endif
    rf_close(f->id);
  }
  else if (f->kind == LISTENER) osnet_unlisten((uint16_t)f->id);
  else if (f->kind == CONN) osnet_close(f->id);
  f->kind = NONE;
  return unit_or(result);
}
FPR_FN(fpr_g_Os_x2eclose, h_close, 1);

/* ---- readiness ----------------------------------------------------------- */
static V h_ready(V fdv) { return fd_readable(fd_of(fdv)) ? V_TRUE : V_FALSE; }
FPR_FN(fpr_g_Os_x2eready, h_ready, 1);

static const struct { hdr_t h; V value; } ready_yes = {{T_RESULT, 0}, V_TRUE};
static const struct { hdr_t h; V value; } ready_no = {{T_RESULT, 0}, V_FALSE};
static V h_ready_for(V fdv, V maskv) {
  fd_t *f = fd_of(fdv);
  if (!ISINT(maskv) || UNTAG(maskv) < 1 || UNTAG(maskv) > 3) return err("readiness mask must be 1, 2 or 3");
  if (!f) return err("invalid descriptor");
  int mask = (int)UNTAG(maskv);
  int yes = ((mask & 1) && fd_readable(f)) || ((mask & 2) && (f->kind != CONN || osnet_writable(f->id)));
  return yes ? (V)&ready_yes : (V)&ready_no;
}
FPR_FN(fpr_g_Os_x2ereadyFor, h_ready_for, 2);

/* The descriptors of a list that are ready, in the list's order. Nothing
 * ready answers the static Nil, so an idle server allocates nothing. */
static V poll_from(V c) {
  if (!(ISPTR(c) && TID(c) == T_LIST && ((hdr_t *)c)->var == 1)) return V_NIL;
  V f = ((V *)((char *)c + 8))[0];
  V rest = poll_from(((V *)((char *)c + 8))[1]);
  return ISINT(f) && fd_readable(fd_of(f)) ? cons(f, rest) : rest;
}
static V h_poll(V fdsv) {
  osnet_poll();
  /* Iterative for long lists would need a buffer; the recursion is one
   * small frame a descriptor, and a list comes from a map of open
   * connections, which the board's 255 bounds. */
  return poll_from(fdsv);
}
FPR_FN(fpr_g_Os_x2epoll, h_poll, 1);

/* ---- Os.watch*: waiting on descriptors without a timer ---------------------
 *   Os.watchOpen       : Unit -> Result Int String   a watcher; its interrupt source
 *   Os.watchArm        : Int -> List Int -> Unit     wait until one of these is readable (Nil: on none)
 *   Os.watchTake       : Int -> List Int             what was ready, and forget it
 *   Os.watchArmEvents  : Int -> List (Int, Int) -> Int -> Result Unit String
 *                        wait on (descriptor, mask) pairs, mask 1 readable,
 *                        2 writable, 3 either, for at most that many
 *                        microseconds (-1: no limit)
 *   Os.watchTakeEvents : Int -> List (Int, Int)      what was ready and how; Nil after a time limit
 *   Os.watchClose      : Int -> Bool                 True once closed
 *
 * The hosted machine's contract (machine/posix/os_watch.c in the FP-RISC
 * tree): one-shot, so after a raise the watcher waits on nothing until it
 * is armed again; level-triggered underneath, so what arrived while it was
 * disarmed is found by the next arm; a bad descriptor counts as ready in
 * both directions; arming by events drops readiness not yet taken, so a
 * replaced set leaves nothing behind. Os.watchArm is the events form with
 * every mask 1 and no limit, except that, as there, it keeps what is not
 * yet taken.
 *
 * There a host thread blocks in poll(2) and raises an interrupt. Here
 * nothing blocks and nothing interrupts: the scheduler asks for a pending
 * interrupt on every pass (hal_irq_claim), the board passes the question on
 * to os_watch_claim, and that looks at the armed descriptors and the
 * clock. The stack itself is moved along by the board's osnet_poll, which
 * the scheduler's idle wait calls, so with every actor waiting the loop is:
 * poll the link, look at the descriptors, deliver. A watcher's source is
 * claimed once and stays masked until the bound actor acknowledges it
 * (Sys.irqAck), as a device's would.
 *
 * Sources count from 1 and a closed one is given out again. One hart: no
 * locking. */
#ifdef OS_WATCHER
typedef struct { sw fd; uint8_t mask; } event_t;
typedef struct {
  uint8_t open, armed, masked;
  event_t *want, *ready;
  uint32_t nwant, cap_want, nready, cap_ready;
  uint64_t deadline; /* on hal_mtime's clock; 0: none */
} watch_t;
static watch_t *watches; /* source s is watches[s - 1] */
static uint32_t watch_cap;
enum { MTIME_PER_US = 10 }; /* the runtime's timebase is 10 MHz */

static watch_t *watch_of(V irqv, const char *who) {
  if (!ISINT(irqv)) fpr_cpanic(who);
  sw s = UNTAG(irqv);
  if (s < 1 || (uw)s > watch_cap || !watches[s - 1].open) fpr_cpanic(who);
  return &watches[s - 1];
}
static int watch_room(event_t **list, uint32_t *cap, uint32_t need) {
  if (need <= *cap) return 1;
  uint32_t c = *cap ? *cap : 16;
  while (c < need) c *= 2;
  event_t *grown = *list ? buddy_realloc(*list, c * sizeof **list) : buddy_alloc(c * sizeof **list);
  if (!grown) return 0;
  *list = grown;
  *cap = c;
  return 1;
}
static int is_cons(V c) { return ISPTR(c) && TID(c) == T_LIST && ((hdr_t *)c)->var == 1; }
#define FIELD(c, i) (((V *)((char *)(c) + 8))[i])

static V h_watch_open(V u) {
  (void)u;
  uint32_t i = 0;
  while (i < watch_cap && watches[i].open) i++;
  if (i >= watch_cap) {
    uint32_t cap = watch_cap ? watch_cap * 2 : 4;
    watch_t *grown = watches ? buddy_realloc(watches, cap * sizeof *grown) : buddy_alloc(cap * sizeof *grown);
    if (!grown) return err("out of memory");
    for (uint32_t k = watch_cap; k < cap; k++) grown[k] = (watch_t){0};
    watches = grown;
    watch_cap = cap;
  }
  watches[i] = (watch_t){.open = 1};
  return ok(TAG((sw)i + 1));
}
FPR_FN(fpr_g_Os_x2ewatchOpen, h_watch_open, 1);

static V h_watch_arm(V irqv, V fdsv) {
  watch_t *w = watch_of(irqv, "Os.watchArm: no such watcher");
  w->nwant = 0;
  for (V c = fdsv; is_cons(c); c = FIELD(c, 1)) {
    V f = FIELD(c, 0);
    if (!ISINT(f)) fpr_cpanic("Os.watchArm: a descriptor is not an Int");
    if (!watch_room(&w->want, &w->cap_want, w->nwant + 1)) fpr_cpanic("Os.watchArm: out of memory");
    w->want[w->nwant++] = (event_t){UNTAG(f), 1};
  }
  w->deadline = 0;
  w->armed = w->nwant > 0;
  return V_UNIT;
}
FPR_FN(fpr_g_Os_x2ewatchArm, h_watch_arm, 2);

static V h_watch_arm_events(V irqv, V eventsv, V usv) {
  if (!ISINT(usv) || UNTAG(usv) < -1) return err("invalid watcher timeout");
  uint32_t n = 0;
  for (V c = eventsv; is_cons(c); c = FIELD(c, 1)) {
    V pair = FIELD(c, 0);
    if (!ISPTR(pair) || TID(pair) != T_TUP2) return err("watch event must be (fd, mask)");
    V fd = FIELD(pair, 0), mask = FIELD(pair, 1);
    if (!ISINT(fd) || UNTAG(fd) < 0) return err("invalid watch descriptor");
    if (!ISINT(mask) || UNTAG(mask) < 1 || UNTAG(mask) > 3) return err("invalid watch direction");
    n++;
  }
  watch_t *w = watch_of(irqv, "Os.watchArmEvents: no such watcher");
  w->nready = 0; /* a new set must not inherit the old one's readiness */
  w->nwant = 0;
  w->deadline = 0;
  w->armed = 0;
  /* without room it fails disarmed: the old set is not left watching */
  if (!watch_room(&w->want, &w->cap_want, n)) return err("out of memory");
  for (V c = eventsv; is_cons(c); c = FIELD(c, 1)) {
    V pair = FIELD(c, 0);
    w->want[w->nwant++] = (event_t){UNTAG(FIELD(pair, 0)), (uint8_t)UNTAG(FIELD(pair, 1))};
  }
  if (UNTAG(usv) >= 0) w->deadline = hal_mtime() + (uint64_t)UNTAG(usv) * MTIME_PER_US + 1; /* never the 0 that means none */
  w->armed = n > 0 || w->deadline;
  return ok(V_UNIT);
}
FPR_FN(fpr_g_Os_x2ewatchArmEvents, h_watch_arm_events, 3);

/* The list is built from a buffer the watcher no longer holds: building it
 * allocates, and an allocation may let another actor run. */
static V watch_take(V irqv, int events, const char *who) {
  watch_t *w = watch_of(irqv, who);
  event_t *got = w->ready;
  uint32_t n = w->nready;
  w->ready = 0;
  w->nready = w->cap_ready = 0;
  V list = V_NIL;
  while (n) {
    event_t e = got[--n];
    V item = TAG(e.fd);
    if (events) {
      V pair[2] = {item, TAG((sw)e.mask)};
      item = cell(T_TUP2, 0, 2, pair);
    }
    list = cons(item, list);
  }
  if (got) buddy_free(got);
  return list;
}
static V h_watch_take(V irqv) { return watch_take(irqv, 0, "Os.watchTake: no such watcher"); }
FPR_FN(fpr_g_Os_x2ewatchTake, h_watch_take, 1);
static V h_watch_take_events(V irqv) { return watch_take(irqv, 1, "Os.watchTakeEvents: no such watcher"); }
FPR_FN(fpr_g_Os_x2ewatchTakeEvents, h_watch_take_events, 1);

static V h_watch_close(V irqv) {
  watch_t *w = watch_of(irqv, "Os.watchClose: no such watcher");
  if (w->want) buddy_free(w->want);
  if (w->ready) buddy_free(w->ready);
  *w = (watch_t){0};
  return V_TRUE;
}
FPR_FN(fpr_g_Os_x2ewatchClose, h_watch_close, 1);

/* The source of a watcher with something ready or its time limit passed,
 * now disarmed and masked, or 0. Called on every pass of the scheduler: it
 * allocates only when a ready list grows, and touches no device (the clock
 * is read only for a watcher that has a limit). */
sw os_watch_claim(void) {
  for (uint32_t i = 0; i < watch_cap; i++) {
    watch_t *w = &watches[i];
    if (!w->open || !w->armed || w->masked) continue;
    uint32_t before = w->nready;
    for (uint32_t k = 0; k < w->nwant; k++) {
      sw n = w->want[k].fd;
      const fd_t *f = n >= FIRST_FD && (uw)n < fd_cap && fds[n].kind ? &fds[n] : 0;
      uint8_t mask = !f ? 3 : (uint8_t)(w->want[k].mask & ((fd_readable(f) ? 1 : 0) | (f->kind != CONN || osnet_writable(f->id) ? 2 : 0)));
      if (!mask) continue;
      if (!watch_room(&w->ready, &w->cap_ready, w->nready + 1)) fpr_cpanic("Os.watch: out of memory");
      w->ready[w->nready++] = (event_t){n, mask};
    }
    if (w->nready == before && !(w->deadline && hal_mtime() >= w->deadline)) continue;
    w->armed = 0;
    w->deadline = 0;
    w->masked = 1;
    return (sw)i + 1;
  }
  return 0;
}
void os_watch_ack(uw source) {
  if (source >= 1 && source <= watch_cap) watches[source - 1].masked = 0;
}
#else
/* No watcher on this board: std/poller, told so, asks Os.poll on a timer. */
static V h_watch_open(V u) { MARK('W'); (void)u; return err("no descriptor watcher on this board"); }
FPR_FN(fpr_g_Os_x2ewatchOpen, h_watch_open, 1);
static V h_watch_arm(V irq, V fdsv) { (void)irq; (void)fdsv; fpr_cpanic("Os.watchArm: no watcher was opened (Os.watchOpen fails on this board)"); return V_UNIT; }
FPR_FN(fpr_g_Os_x2ewatchArm, h_watch_arm, 2);
static V h_watch_take(V irq) { (void)irq; fpr_cpanic("Os.watchTake: no watcher was opened (Os.watchOpen fails on this board)"); return V_NIL; }
FPR_FN(fpr_g_Os_x2ewatchTake, h_watch_take, 1);
static V h_watch_close(V irq) { (void)irq; return V_TRUE; }
FPR_FN(fpr_g_Os_x2ewatchClose, h_watch_close, 1);
static V h_watch_arm_events(V irq, V events, V us) { (void)irq; (void)events; (void)us; fpr_cpanic("Os.watchArmEvents: no watcher was opened (Os.watchOpen fails on this board)"); return V_UNIT; }
FPR_FN(fpr_g_Os_x2ewatchArmEvents, h_watch_arm_events, 3);
static V h_watch_take_events(V irq) { (void)irq; fpr_cpanic("Os.watchTakeEvents: no watcher was opened (Os.watchOpen fails on this board)"); return V_NIL; }
FPR_FN(fpr_g_Os_x2ewatchTakeEvents, h_watch_take_events, 1);
#endif

/* ---- listeners ----------------------------------------------------------- */
static V h_listen(V addrv, V portv) { MARK('L');
  (void)want_str(addrv, "Os.listen: the address is not a String"); /* which address is the carrier's business */
  if (!ISINT(portv) || UNTAG(portv) < 1 || UNTAG(portv) > 65535) return err("the port must be 1..65535 (this board cannot pick one)");
  const char *why = "";
  if (osnet_listen((uint16_t)UNTAG(portv), &why)) return err(why);
  int fd = fd_new(LISTENER, (int32_t)UNTAG(portv));
  if (fd < 0) { osnet_unlisten((uint16_t)UNTAG(portv)); return err(rf_error(RF_ENOMEM)); }
  return ok(TAG(fd));
}
FPR_FN(fpr_g_Os_x2elisten, h_listen, 2);

static V h_accept(V fdv) {
  fd_t *f = fd_of(fdv);
  if (!f || f->kind != LISTENER) return err(f ? "Socket operation on non-socket" : rf_error(RF_EBADF));
  char peer[64];
  int id = osnet_accept((uint16_t)f->id, peer, sizeof peer);
  if (id < 0) return err("again");
  MARK('A');
  int fd = fd_new(CONN, id);
  if (fd < 0) { osnet_close(id); return err("busy: Cannot allocate memory"); }
  V pair[2] = {TAG(fd), str(peer, text_len(peer))};
  return ok(cell(T_TUP2, 0, 2, pair));
}
FPR_FN(fpr_g_Os_x2eaccept, h_accept, 1);

static V h_local_port(V fdv) {
  fd_t *f = fd_of(fdv);
  if (!f || f->kind != LISTENER) return err(rf_error(RF_EBADF));
  return ok(TAG(f->id));
}
FPR_FN(fpr_g_Os_x2elocalPort, h_local_port, 1);

static V h_connect(V hostv, V portv) { (void)hostv; (void)portv; return err("outgoing connections are not carried on this board"); }
FPR_FN(fpr_g_Os_x2econnect, h_connect, 2);

/* ---- clock --------------------------------------------------------------- */
static uint32_t seconds_now(void) {
  uint64_t ms = osnet_epoch_ms();
  return (uint32_t)(ms ? ms / 1000 : hal_mtime() / 10000000u); /* no calendar: seconds since start */
}
static V h_wall_clock(V u) { MARK('C'); (void)u; return count(seconds_now()); }
FPR_FN(fpr_g_Os_x2ewallClock, h_wall_clock, 1);
/* UTC: nothing here knows a zone */
static V h_tz_offset(V secs) { (void)secs; return TAG(0); }
FPR_FN(fpr_g_Os_x2etzOffset, h_tz_offset, 1);

/* ---- the rest of a hosted machine ---------------------------------------- */
static V h_run(V argv, V in, V cwd, V env, V ms) { (void)argv; (void)in; (void)cwd; (void)env; (void)ms; return err("no other programs to run on this board"); }
FPR_FN(fpr_g_Os_x2erun, h_run, 5);
/* Native.attach : String -> Result String String. std/reloadgate (behind
 * std/live's reload of a rebuilt program) asks the machine to load compiled
 * code from a file. Nothing is loaded into this kernel: its one program is
 * linked in. */
static V h_native_attach(V path) { (void)path; return err("no code is loaded into a running program on this board"); }
FPR_FN(fpr_g_Native_x2eattach, h_native_attach, 1);
static V h_exec(V argv) { (void)argv; return err("no other programs to run on this board"); }
FPR_FN(fpr_g_Os_x2eexec, h_exec, 1);

/* The program's arguments are fixed when the kernel is built
 * (-DOS_ARGS="\"--port=6700 --store=data/x\""), split at spaces. */
#ifndef OS_ARGS
#define OS_ARGS ""
#endif
static V args_from(const char *s) {
  while (*s == ' ') s++;
  if (!*s) return V_NIL;
  uw n = 0;
  while (s[n] && s[n] != ' ') n++;
  V rest = args_from(s + n);
  return cons(str(s, n), rest);
}
static V h_args(V u) { MARK('G'); (void)u; return args_from(OS_ARGS); }
FPR_FN(fpr_g_Sys_x2eargs, h_args, 1);
static V h_name(V u) { (void)u; return str("server", 6); }
FPR_FN(fpr_g_Sys_x2ename, h_name, 1);
static V h_env(V name) { MARK('e'); (void)want_str(name, "Sys.env: the name is not a String"); return fpr_mkresult(1, "unset"); }
FPR_FN(fpr_g_Sys_x2eenv, h_env, 1);
/* Diagnostics go out raw, outside the link's frames, as the runtime's own
 * panics do: a host shows raw bytes with or without a session, and a
 * program that fails before anyone attached must still be heard. */
static void raw_text(const char *s, uw n) { for (uw i = 0; i < n; i++) hal_putc(s[i]); }
static V h_stderr(V s) {
  const str_t *t = want_str(s, "Sys.stderr: expected a String");
  raw_text((const char *)t->bytes, t->len);
  return V_UNIT;
}
FPR_FN(fpr_g_Sys_x2estderr, h_stderr, 1);
/* monotonic microseconds modulo 2^30, as the hosted 32-bit machine gives:
 * right for intervals, which is what it is for */
static V h_time_us(V u) { (void)u; return TAG((sw)((hal_mtime() / 10u) & 0x3fffffffu)); }
FPR_FN(fpr_g_Sys_x2etimeUs, h_time_us, 1);
static V h_exit(V code) {
  if (!ISINT(code)) fpr_cpanic("Sys.exit: expected an Int");
  static const char said[] = "server: the program called Sys.exit ";
  raw_text(said, sizeof said - 1);
  sw n = UNTAG(code);
  char digits[12];
  int k = 0;
  if (n < 0) { hal_putc('-'); n = -n; }
  do { digits[k++] = (char)('0' + n % 10); n /= 10; } while (n);
  while (k) hal_putc(digits[--k]);
  hal_putc('\n');
  hal_poweroff((int)UNTAG(code));
  return V_UNIT;
}
FPR_FN(fpr_g_Sys_x2eexit, h_exit, 1);
