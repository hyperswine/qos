/* Starts the second HP core, for the network worker (RAM only) or as a
 * runtime hart (P4_SMP; from RAM or from flash). Register definitions from
 * esp32p4 hw_ver1 hp_sys_clkrst_reg.h, hp_system_reg.h, pmu_reg.h,
 * cpu_utility_ll.h and esp32p4.rom.ld (Arduino P4 ES 3.3.7).
 * Both loaders write back PSRAM and invalidate both I-caches.
 * As the network worker this core never enters FP-RISC and has no runtime
 * hart or allocator. */
#if defined(P4_PERSIST) && !defined(P4_SMP)
#error The network worker needs a RAM kernel: it runs outside the kernel lock, which is what keeps the other core out of a flash operation
#endif
#if defined(P4_SMP) ? FPR_NHARTS != 2 : FPR_NHARTS != 1
#error P4_SMP runs two runtime harts; the network worker runs one
#endif
extern void p4_secondary(void);
#ifdef P4_SMP
/* The second core is the runtime's hart 1: it waits for hart 0's
 * fpr_rt_init, as a secondary does on any board (machine/virt/crt0.S). */
extern volatile uint32_t fpr_smp_go;
void fpr_hart_secondary(int id);
static void worker_loop(void) {
  while (!__atomic_load_n(&fpr_smp_go, __ATOMIC_ACQUIRE)) {}
  fpr_hart_secondary(1);
}
#else
static void worker_loop(void);
#endif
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
enum { STALL = 0x50115200, STALLED = 0x500e5064, CLOCK = 0x500e6014, RESET = 0x500e60c0 };
#if defined(P4_SMP) && defined(P4_PERSIST)
/* ---- the flash, with two cores -----------------------------------------------
 * The loader's flash service suspends the second-level cache for each
 * operation (flash.c), and everything a hart runs and reads is behind that
 * cache: the kernel is in PSRAM. The hart that asked is on the loader's own
 * stack in internal memory by then. The other one is not, so it is stalled
 * for the operation: the PMU holds it between two instructions and lets it
 * go on afterwards, as ESP-IDF does to the other core when it has no
 * scheduler to ask.
 *
 * One operation is at most a sector erased (tens of ms) or 256 bytes read
 * or written; the other hart runs between them, so a save of many sectors
 * holds it for a few tens of ms at a time, not for the save.
 *
 * Every caller holds the kernel lock (os.c's Os.* calls and the scheduler's
 * osnet_poll), so one hart is here at a time and the two never stall each
 * other. The stalled hart holds nothing the service needs: the service
 * takes no lock and touches only internal memory and the flash.
 *
 * With the LP monitor, both heartbeats are beaten after each operation, in
 * the stall, where this hart is the only writer of either: a long save is
 * progress, and the other hart may be waiting for the kernel lock the whole
 * time with no scheduler pass of its own. */
static p4_io flash_service;
static int second_running;
static int flash_alone(unsigned op, uint32_t at, void *buf, uint32_t n) {
  if (!second_running) return flash_service(op, at, buf, n); /* boot: the second core is still in reset */
  uint32_t hart;
  __asm__ volatile("csrr %0, mhartid" : "=r"(hart));
  unsigned shift = hart ? 24 : 16; /* the other core's stall code: core 1 in bits 16-23, core 0 in 24-31 */
  uint32_t stalled = hart ? BIT(0) : BIT(1);
  REG(STALL) = (REG(STALL) & ~(0xffu << shift)) | (0x86u << shift);
  __asm__ volatile("fence iorw,iorw" ::: "memory");
  /* The status bit follows within a few cycles. It is not waited for
   * without end: the chip does not set it for a core that was waiting for
   * an interrupt (cpu_utility_ll.h), which no hart here does, but a wait
   * that can never end is not worth a hang on the day one does. */
  for (unsigned i = 0; i < 100000 && !(REG(STALLED) & stalled); i++) {}
  int rc = flash_service(op, at, buf, n);
#ifdef P4_MANAGER
  lp_beat(0);
  lp_beat(1);
#endif
  REG(STALL) |= 0xffu << shift;
  while (REG(STALLED) & stalled) {}
  return rc;
}
#endif
static int launch_worker(void) {
  void (*boot)(uintptr_t) = (void (*)(uintptr_t))0x4fc000a8;
  if (p4_revision() != 103) return 0;
  REG(STALL) = (REG(STALL) & ~0xff0000u) | 0x860000u;
  __asm__ volatile("fence iorw,iorw" ::: "memory");
  /* After power-on the second core is held in reset, and that is where it
   * is taken from. After a software reset it is not: the reset (the LP
   * monitor's, on a stopped hart) restarts the chip but leaves this bit as
   * the last life set it, and the core out of reset. Nothing before this
   * kernel starts that core (the ROM and the second-stage bootloader run
   * on the first), so it is this kernel's own, from before: it is stalled
   * above and put back in reset here, and then started as after power-on.
   * Without this the board stopped at "worker did not qualify" after
   * every reset the monitor made. */
  if (!(REG(RESET) & BIT(8))) {
    REG(RESET) |= BIT(8);
    __asm__ volatile("fence iorw,iorw" ::: "memory");
    for (uint64_t until = p4_now_us() + 1000; p4_now_us() < until;) {}
  }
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
#if defined(P4_SMP) && defined(P4_PERSIST)
  second_running = 1;
#endif
  return 1;
}
