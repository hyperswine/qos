static unsigned kernel_owner;
static void scheduler_progress(void);
void os_kernel_enter(void) {
  unsigned me = kernel_me(), free = 0;
  /* A hart that is running actors back to back passes no scheduler hook
   * the board sees, but its actors call in here: that is its progress. */
  scheduler_progress();
  while (!__atomic_compare_exchange_n(&kernel_owner, &free, me, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) free = 0;
}
void os_kernel_leave(void) { __atomic_store_n(&kernel_owner, 0, __ATOMIC_RELEASE); }
/* for a scheduler: never waits, so an idle hart does not queue behind a
 * long kernel call on the other */
static int kernel_try(void) {
  unsigned me = kernel_me(), free = 0;
  if (__atomic_load_n(&kernel_owner, __ATOMIC_RELAXED) == me) {
    say("P4: a kernel call ended in a panic; its lock is taken over\n");
    return 1;
  }
  return __atomic_compare_exchange_n(&kernel_owner, &free, me, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

/* IRQ acknowledgements can race with watcher growth on the other hart. */
void hal_irq_ack(uw source) {
  os_kernel_enter();
  os_watch_ack(source);
  os_kernel_leave();
}
