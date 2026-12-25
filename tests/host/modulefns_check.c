/* Intent: the way back from Sys.fnWord (loader/process.c), for
 * tests/modulefns.fpr: the function that an IFn answer's word carries. */
#include "fpr.h"
static V word_fn(V word) { return word; }
FPR_FN(fpr_g_wordFn, word_fn, 1);
