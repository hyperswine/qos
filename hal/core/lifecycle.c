/* Intent: Native no-op lifecycle hooks (Sys.shutdownRequested, shutdownBegin,
 * shutdownComplete, ready) and timed-receive inclusion (hal/timed_receive.c)
 * for QOS Native kernels, processes, and Spectre images.
 * Invariant: native targets have no host SIGTERM or readiness file, so
 * shutdownRequested always returns 0 and transitions are harmless no-ops. */

/* Native has no host SIGTERM or readiness file. The FP-RISC lifecycle
 * coordinator remains useful for ordinary startup-app completion. */
#include "fpr.h"
#include "../timed_receive.c" /* Sys.receiveUntil / receiveFromUntil / waitInbox */

static V lifecycle_requested(V u) { (void)u; return TAG(0); }
static V lifecycle_begin(V u) { (void)u; return V_UNIT; }
static V lifecycle_complete(V status) { (void)status; return V_UNIT; }
static V lifecycle_ready(V u) { (void)u; return V_UNIT; }

FPR_FN(fpr_g_Sys_x2eshutdownRequested, lifecycle_requested, 1);
FPR_FN(fpr_g_Sys_x2eshutdownBegin, lifecycle_begin, 1);
FPR_FN(fpr_g_Sys_x2eshutdownComplete, lifecycle_complete, 1);
FPR_FN(fpr_g_Sys_x2eready, lifecycle_ready, 1);
