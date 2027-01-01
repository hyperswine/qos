/* RAM only. Register definitions from esp32p4 hw_ver1 hp_sys_clkrst_reg.h,
 * pmu_reg.h, cpu_utility_ll.h and esp32p4.rom.ld (Arduino P4 ES 3.3.7).
 * The loader already writes back PSRAM and invalidates both I-caches.
 * This core never enters FP-RISC and has no runtime hart or allocator. */
#if defined(P4_PERSIST) || FPR_NHARTS != 1
#error The network worker needs a RAM kernel and one runtime hart
#endif
extern void p4_secondary(void);
static void worker_loop(void);
static unsigned phase, shared_sum, challenge, response;
enum { TEST_ROUNDS = 50000 };

static void contend(void) {
  for (unsigned i = 0; i < TEST_ROUNDS; ++i)
    __atomic_fetch_add(&shared_sum, 1, __ATOMIC_RELAXED);
}
static void publish(unsigned stage) { __atomic_store_n(&phase, stage, __ATOMIC_RELEASE); }
static int await_stage(unsigned stage) {
  uint64_t end = p4_now_us() + 2000000;
  while (__atomic_load_n(&phase, __ATOMIC_ACQUIRE) != stage)
    if (p4_now_us() > end) return 0;
  return 1;
}
void p4_worker_entry(unsigned hart) {
  if (hart != 1) return;
  publish(1);
  while (__atomic_load_n(&phase, __ATOMIC_ACQUIRE) != 2) {}
  response = ~challenge;
  contend();
  publish(3);
  while (__atomic_load_n(&phase, __ATOMIC_ACQUIRE) != 4) {}
  worker_loop();
}
static int launch_worker(void) {
  enum { STALL = 0x50115200, CLOCK = 0x500e6014, RESET = 0x500e60c0 };
  void (*boot)(uintptr_t) = (void (*)(uintptr_t))0x4fc000a8;
  /* Only take ownership from the hardware reset state. */
  if (p4_revision() != 103 || !(REG(RESET) & BIT(8))) return 0;
  REG(STALL) = (REG(STALL) & ~0xff0000u) | 0x860000u;
  boot((uintptr_t)p4_secondary);
  REG(CLOCK) |= BIT(4);
  REG(RESET) &= ~BIT(8);
  __asm__ volatile("fence iorw,iorw" ::: "memory");
  REG(STALL) |= 0xff0000u;
  if (!await_stage(1)) return 0;
  boot(0);
  challenge = (uint32_t)p4_now_us();
  publish(2);
  contend();
  if (!await_stage(3) || shared_sum != 2 * TEST_ROUNDS || response != ~challenge) return 0;
  say("P4 hart 1: PSRAM visibility and 100000 atomic increments OK\n");
  publish(4);
  return 1;
}
