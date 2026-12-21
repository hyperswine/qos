/* Single hart only. Observe successful buddy requests after the allocator
 * releases its lock. All counts include kernel services and warm caches.
 * No allocation or serial output inside the hooks. */
#include "fpr.h"
static uw peak, max_stack, stack_reserved, peak_reserved;
static int measuring;
static void sample(void) {
  if (!measuring)
    return;
  uw used = buddy_arena_size() - buddy_free_bytes();
  if (used > peak)
    peak = used;
}

void *__real_buddy_alloc(uw);
void *__real_buddy_alloc_try(uw, int *);
void *__real_buddy_realloc(void *, uw);
void *__wrap_buddy_alloc(uw n) {
  void *p = __real_buddy_alloc(n);
  if (p)
    sample();
  return p;
}
void *__wrap_buddy_alloc_try(uw n, int *busy) {
  void *p = __real_buddy_alloc_try(n, busy);
  if (p)
    sample();
  return p;
}
void *__wrap_buddy_realloc(void *old, uw n) {
  void *p = __real_buddy_realloc(old, n);
  if (p)
    sample();
  return p;
}

/* Stacks grow downward. A warm stack may cover multiple activations.
 * Count its reservation once and retain the deepest observed watermark. */
static struct {
  unsigned char *p;
  uw size;
} stacks[96];
static void watermark(unsigned char *p, uw n) {
  uw untouched = 0;
  while (untouched < n && p[untouched] == 0xa5)
    ++untouched;
  if (n - untouched > max_stack)
    max_stack = n - untouched;
}
void hal_stack_guard(void *p, uw n) {
  for (unsigned i = 0; i < 96; i++)
    if (!stacks[i].p) {
      stacks[i].p = p;
      stacks[i].size = n;
      for (uw j = 0; j < n; j++)
        ((unsigned char *)p)[j] = 0xa5;
      stack_reserved += n;
      if (stack_reserved > peak_reserved)
        peak_reserved = stack_reserved;
      return;
    }
  fpr_cpanic("stack meter overflow");
}
void hal_stack_unguard(void *p, uw n) {
  for (unsigned i = 0; i < 96; i++)
    if (stacks[i].p == p) {
      watermark(p, n);
      stack_reserved -= stacks[i].size;
      stacks[i].p = 0;
      return;
    }
}
static V metric(V which) {
  switch (UNTAG(which)) {
  case 0:
    measuring = 1;
    peak = 0;
    sample();
    return TAG(buddy_arena_size());
  case 1:
    return TAG(peak);
  case 4:
    return TAG(fpr_mem_cached_bytes());
  case 2:
    for (unsigned i = 0; i < 96; i++)
      if (stacks[i].p)
        watermark(stacks[i].p, stacks[i].size);
    return TAG(max_stack);
  default:
    return TAG(peak_reserved);
  }
}
FPR_FN(fpr_g_Sys_x2ecounterMetric, metric, 1);
