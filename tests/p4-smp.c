/* Stress the board's lock with moving watcher storage and script the
 * PMU handshake, including both directions of failure. */
#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "../hal/esp32p4/admission.h"

typedef uintptr_t uw;
static _Thread_local unsigned me = 1;
static unsigned kernel_me(void) { return me; }
static void scheduler_progress(void) {}
static void say(const char *msg) { (void)msg; abort(); }
static unsigned *slots;
static void os_watch_ack(uw source);
#include "../hal/esp32p4/kernel-lock.inc"
static void os_watch_ack(uw source) {
  assert(__atomic_load_n(&kernel_owner,__ATOMIC_RELAXED) == me);
  slots[source - 1]++;
}
static void *ack_loop(void *arg) {
  (void)arg;
  me = 2;
  for (unsigned i = 0; i < 50000; ++i) hal_irq_ack(1);
  return NULL;
}

enum { STALL, STALLED };
static volatile uint32_t regs[2];
#define REG(i) regs[i]
#define BIT(i) (1u << (i))
static unsigned target, fail_start, fail_end, calls;
static void stall_fence(void) {
  unsigned code = (regs[STALL] >> (target ? 16 : 24)) & 255;
  assert(code == 0x86 || code == 255);
  if (code == 0x86 && !fail_start) regs[STALLED] = BIT(target);
  if (code == 255 && !fail_end) regs[STALLED] = 0;
}
#include "../hal/esp32p4/flash-guard.h"
static int service(unsigned op, uint32_t at, void *buf, uint32_t n) {
  (void)at; (void)buf; (void)n;
  assert(regs[STALLED] == BIT(target));
  calls++;
  return op == P4_WRITE ? -2 : 0;
}
int main(void) {
  slots = calloc(1, sizeof *slots);
  pthread_t t;
  assert(!pthread_create(&t, NULL, ack_loop, NULL));
  for (unsigned i = 1; i <= 4096; ++i) {
    unsigned *next = calloc(i, sizeof *next);
    os_kernel_enter();
    *next = *slots;
    free(slots);
    slots = next;
    os_kernel_leave();
  }
  assert(!pthread_join(t, NULL));
  assert(kernel_try() && *slots == 50000);
  os_kernel_leave();
  free(slots);
  for (target = 0; target < 2; ++target) {
    regs[STALL] = 0xffffffff;
    fail_start = 1;
    assert(guarded_io(!target,service,P4_READ,0,NULL,0) == -1);
    assert(!calls && regs[STALL] == 0xffffffff);
    fail_start = 0;
    assert(!guarded_io(!target,service,P4_READ,0,NULL,0));
    assert(guarded_io(!target,service,P4_WRITE,0,NULL,0) == -2);
    assert(calls == 2 && !regs[STALLED]);
    calls = 0;
  }
  target = 1;
  fail_end = 1;
  assert(guarded_io(0,service,P4_READ,0,NULL,0) == -1);
  assert(guarded_io(0,service,P4_READ,0,NULL,0) == -1 && calls == 1);
  assert(p4_can_render(16,16,0,UINT32_MAX));
  assert(!p4_can_render(15,16,0,0));
  assert(p4_can_render(24,16,4,1));
  assert(!p4_can_render(23,16,4,1));
  assert(!p4_can_render(UINT32_MAX,1,2,UINT32_MAX));
  puts("p4-smp: PASS");
}
