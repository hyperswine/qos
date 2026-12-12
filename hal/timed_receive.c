/* Intent: Deadline-bounded actor receive primitives (Sys.receiveUntil,
 * Sys.receiveFromUntil, Sys.waitInbox) built on the pinned FP-RISC runtime's
 * fpr_wait_{any,from}_until_c hooks; included by hal/core/lifecycle.c and
 * qos/appside/hal.c.
 * Invariant: deadlines are absolute Sys.uptimeMs (10 MHz timebase); queued
 * messages are delivered even past the deadline; timeouts return a static Err
 * ("deadline") without heap allocation. */
#include "fpr.h"

/* receiveNow's direct entry (actors.c FPR_FN): Ok message | Err "empty" */
V fpr_g_receiveNow_call1(V me);

static const struct { uint32_t tid, var; uw len; uint8_t bytes[16]; } __attribute__((aligned(8))) qtr_deadline_s = {T_STR, 0, 8, "deadline"};
static const struct { uint32_t tid, var; V f; } __attribute__((aligned(8))) qtr_deadline = {T_RESULT, 1, (V)&qtr_deadline_s};

static uint64_t qtr_ticks(V until);
static int qtr_empty(V result);
static void qtr_park(V me, V from, uint64_t deadline, uint64_t slice_us);

/* ---- FP-RISC timed-receive surface ---- */

static V qtr_receive_until(V me, V until) {
  uint64_t deadline = qtr_ticks(until);
  for (;;) {
    V r = fpr_g_receiveNow_call1(me);
    if (((hdr_t *)r)->var == 0) return r;
    if (hal_mtime() >= deadline) return (V)&qtr_deadline;
    qtr_park(me, 0, deadline, 1000000);
  }
}

static V qtr_receive_from_until(V me, V from, V until) {
  if (ISINT(from) || !from) fpr_cpanic("Sys.receiveFromUntil: sender is not an actor");
  uint64_t deadline = qtr_ticks(until);
  for (;;) {
    V r = fpr_receive_from_now_c(me, from);
    if (((hdr_t *)r)->var == 0 || !qtr_empty(r)) return r; /* a message, or the sender ended */
    if (hal_mtime() >= deadline) return (V)&qtr_deadline;
    qtr_park(me, from, deadline, 100);
  }
}

static V qtr_wait_inbox(V me, V until) {
  return TAG(fpr_wait_any_until_c(me, qtr_ticks(until)));
}

FPR_FN(fpr_g_Sys_x2ereceiveUntil, qtr_receive_until, 2);
FPR_FN(fpr_g_Sys_x2ereceiveFromUntil, qtr_receive_from_until, 3);
FPR_FN(fpr_g_Sys_x2ewaitInbox, qtr_wait_inbox, 2);

/* ---- Helpers ---- */

static uint64_t qtr_ticks(V until) {
  if (!ISINT(until)) fpr_cpanic("timed receive: deadline must be an Int (ms)");
  sw ms = UNTAG(until);
  if (ms <= 0) return 0;
  if ((uint64_t)ms > UINT64_MAX / 10000) return UINT64_MAX;
  return (uint64_t)ms * 10000;
}

static int qtr_empty(V result) {
  str_t *why = (str_t *)FPR_FLD(result, 0);
  return why->len == 5 && why->bytes[0] == 'e' && why->bytes[1] == 'm' &&
         why->bytes[2] == 'p' && why->bytes[3] == 't' && why->bytes[4] == 'y';
}

/* One park until a message (from `from`, or any when 0) or the deadline.
 * Falls back to a short sleep when a migrated sleeper entry is cancelling
 * or when running as a plane process without deadline-receive ABI. */
static void qtr_park(V me, V from, uint64_t deadline, uint64_t slice_us) {
  int waited = from ? fpr_wait_from_until_c(me, from, deadline) : fpr_wait_any_until_c(me, deadline);
  if (waited) return;
  if (!fpr_plane_actors) { fpr_actor_sleep_us(1); return; }
  uint64_t now = hal_mtime();
  uint64_t left = deadline > now ? (deadline - now) / 10 : 0;
  if (left > slice_us) left = slice_us;
  fpr_actor_sleep_us((uw)(left ? left : 1));
}
