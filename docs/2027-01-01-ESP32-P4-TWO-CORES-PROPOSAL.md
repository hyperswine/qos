# ESP32-P4: run the QOS server kernel on both fast cores

Kind: proposal, 1 January 2027, read against qos `12022eeb` and FP-RISC
`05678455`. Nothing proposed here is built. "Measured" marks what was run
on the Function EV board (revision 1.3) that day; "from memory" marks
facts about the chip that were not checked against a reference and must be
before any code relies on them.

Intent: decide whether and in what order to use the ESP32-P4's second
high-performance core for the server kernel of `hal/esp32p4`, what has to
change for that to be correct, and what is cheaper if the aim is only
that several browsers are answered promptly.

## 1. What is wrong today

Measured, Logbook booted from flash, one entry in its store, fetched by
name from a Mac on the same Wi-Fi:

| | |
|---|---|
| Ping | 5-7 ms |
| The first page (91,857 bytes), five fetches one after another | first byte 0.36 s, whole 0.44 s |
| Eight fetches at once | one in 0.45 s, the other seven in 3.47-3.60 s each |

One person is served well. Several at once are not, and not in the way
a queue would explain: eight pages rendered one after another would
finish at 0.45 s, 0.9 s, ... 3.6 s, but seven finished together at
3.5 s. That shape fits opening packets that were never answered and
were sent again by the client after 1 s and 3 s. It was not confirmed on
the board (section 6, step 0).

The cause is in how the kernel runs:

- **One core.** `tools/build-esp32p4.sol` builds the runtime with
  `-DFPR_NHARTS=1` (`hal/spectre/actors/spectre-build.sol`, `flagsAt`),
  and `hal/esp32p4/start.S` parks every hart but 0.
- **Nothing interrupts.** `kernel.c` services the Wi-Fi link from the
  scheduler's idle hook (`hal_wfi` calls `osnet_poll`) and from socket
  calls. While an actor renders a page, which takes about 0.3 s, nobody
  reads frames from the C6.

## 2. What the chip has

- Two high-performance cores, rv32imafc. The board runs them at 360 MHz
  (`clock.c`).
- One low-power core, rv32imac, a few tens of MHz, in its own power
  domain with its own small memory. It is not a third worker and this
  proposal does not use it.
- Both fast cores share the 32 MiB PSRAM through one bus at 200 MHz, a
  256 KiB second-level cache (the size this board works at, README) and
  one path to the C6.

## 3. What is already there

- **The runtime schedules actors over several cores.** `FPR_NHARTS`
  sizes per-hart queues, `machine/virt/crt0.S` starts secondaries that
  wait on `fpr_smp_go` and enter `fpr_hart_secondary`, and the allocator
  and image registry take locks. It runs that way under QEMU and on the
  hosted targets.
- **The P4 kernel already links the virt layer's scheduler hooks**
  under other names and supplies its own (`hal_ipi_send`, `hal_timer_arm`
  and the rest are empty in `kernel.c`, because an idle hart here
  returns from `hal_wfi` at once and looks again).
- **The chip has the A extension**, and the kernel is built
  `rv32imac`, so the compiler can emit real atomic instructions.

## 4. What is single-core by construction

Each of these is correct today only because one core runs.

| Where | What assumes one core |
|---|---|
| `hal/spectre/actors/atomic.c` | `__atomic_*_4` by masking interrupts; it refuses to compile unless `FPR_NHARTS == 1` |
| `hal/esp32p4/start.S` | one stack, one trap vector set-up, other harts parked |
| `hal/os/os.c` | the descriptor table, the watcher table and every `Os.*` primitive: "One hart: no locking" |
| `hal/os/ramfs.c`, `store.inc` | the file tree, the dirty flag, the snapshot writer |
| `hal/net/net.c`, `mdns.inc`, `sntp.inc` | one output frame buffer (`out`), connection and listener tables, DHCP state |
| `hal/esp32p4/hosted.c`, `wifi.c` | the SDMMC controller and the frame stream in both directions |
| `hal/os/csprng.c` | the generator's state |
| `hal/esp32p4/flash.c` | `flash_worker` suspends the caches around a flash operation; code and stack must be in internal RAM meanwhile |
| `hal/esp32p4/kernel.c` | `hal_irq_claim` asks the watcher on every scheduler pass; `hal_putc` writes the UART |

The flash row matters most. A save to flash suspends access to external
memory. The kernel and every actor's stack live in PSRAM. A second core
that keeps running during a save would execute from memory that is not
there. It has to be stopped somewhere safe for the length of every
flash operation, and a save of a full 512 KiB bank takes on the order of
seconds (128 sector erases).

## 5. Design

### 5.1 Start the second core

The ROM leaves core 1 stopped. Starting it means enabling its clock,
releasing its reset and giving it an address to begin at. From memory of
ESP-IDF's `cpu_start.c`: a clock-enable bit and a reset bit in
`HP_SYS_CLKRST`, and the ROM call `ets_set_appcpu_boot_addr`. The
register names, the ROM address for this chip revision and whether the
core needs a stall released as well must be read from a reference before
writing code. There is no copy of ESP-IDF on the build machine; the
owner approved a sparse reference clone once (30 December 2026) and
asked to be asked again before another download.

Core 1 then needs what core 0 gets in `start.S` and `clock.c`: a stack
in internal RAM for its scheduler loop, its own trap vector, its
first-level caches in the same state as core 0's, and `tp` set by
`fpr_hart_secondary`. The kernel's entry becomes `crt0.S`'s shape: hart 0
initialises and releases `fpr_smp_go`, hart 1 waits for it.

First check, before any runtime: core 1 prints one line and increments a
counter core 0 reads.

### 5.2 Atomics

Stop linking `atomic.c` in the P4 build and let the compiler use the
chip's own instructions. Whether anything then still calls a
`__atomic_*` routine (one- or two-byte operations do on RISC-V) is read
from the link map; any that remain get a version built on a word-sized
compare-and-swap, not on masking interrupts.

### 5.3 The hosted layer: one lock, one network core

Two rules keep this small.

1. **One lock around the hosted layer.** Every `Os.*` primitive in
   `os.c`, `osnet_poll`, the watcher's claim and acknowledge, and
   `p4_writeback` take one spin lock. `ramfs.c`, `net.c`, the Wi-Fi
   driver and the generator are only reached through those, so they stay
   as they are. The primitives are short: the longest ordinary one copies
   a write into a connection's buffer. Finer locks are not proposed until
   a measurement shows this one contended.
2. **Only core 0 services the link.** `hal_wfi` on core 1 does not call
   `osnet_poll`. Core 0's idle loop does, as now. Then an actor rendering
   on core 1 no longer stops frames being read, which is the point.

Rule 2 only helps if rendering is not on core 0. The runtime places
actors itself and may move them. Two ways to get the effect, to be
chosen by measurement: leave placement alone and accept that a render on
core 0 still blocks the link for its length (half the time, at worst),
or add a timer interrupt on core 0 that services the link (5.5). The
second is the reliable one and is useful on one core too.

### 5.4 Flash saves

While a flash operation runs, core 1 must not touch PSRAM. Proposed:
before `flash_worker` suspends the caches, core 0 sets a flag and waits
for core 1 to acknowledge from a loop whose code and stack are in
internal RAM; core 1 checks the flag where it takes the hosted lock and
in its idle loop, and is also sent an interrupt so a long computation is
stopped too. After the operation core 0 clears the flag.

That interrupt is the first thing in this design that needs a working
interrupt path on the board (trap entry that saves and restores an
actor's registers, the CLIC configured for one source). Until it exists,
saves would be limited to moments when core 1 is known idle, which the
kernel cannot promise. So: **persistent builds stay on one core until
this is built**, and the first two-core kernel is the RAM-loaded or
non-persistent one.

### 5.5 The cheaper alternative: interrupts on one core

If the aim is only "several browsers are answered promptly", a timer
interrupt every few milliseconds that calls `osnet_poll` on the one core
does it: SYNs are answered and acknowledgements sent while a page is
being rendered. It needs the same trap path as 5.4 and a guard so the
interrupt does not enter the hosted layer while an `Os.*` primitive is
inside it (a flag, not a lock: on one core the interrupt simply skips
that tick). It needs no second core, no atomics change and no flash
coordination. It does not make eight renders finish sooner than eight
renders take.

## 6. Order of work

| Step | What | Done when |
|---|---|---|
| 0 | Confirm the cause: print `net_stats` and a count of frames the C6 had waiting, after eight fetches at once | the dropped or late SYNs are seen, or another cause is |
| 1 | Trap path and a timer interrupt on core 0 that services the link (5.5) | eight at once: the last finishes near 8 x 0.45 s and none waits 3 s; single fetch no slower |
| 2 | Core 1 starts, prints, parks (5.1) | three resets, each with the line from core 1 |
| 3 | Atomics from the chip (5.2); the hosted lock (5.3); runtime at `FPR_NHARTS=2`, non-persistent build | Logbook and Inventory serve; 48 fetches, 8 at a time, all whole; ten minutes of load with no trap |
| 4 | Core 1 stopped for flash operations (5.4); persistent build on two cores | the add-then-reset check of 1 January passes ten times under load |

Step 1 is worth doing whatever is decided about the rest, and steps 2 to
4 lean on its trap path.

## 7. What it should buy, and what it will not

- **Several requests at once:** up to twice the throughput, less in
  practice. Both cores fetch from one PSRAM bus, and a page is built in
  PSRAM (raising that bus from 20 to 200 MHz took a third off a page's
  time, README). The number has to be measured; no estimate is offered.
- **One request:** no faster. A page is one actor's work.
- **Power:** two cores spinning in polling loops instead of one. The
  kernel already never sleeps.
- **Memory:** a second scheduler stack in internal RAM, per-hart queues,
  and the runtime's per-hart slabs in PSRAM.

## 8. Risks

- **The start sequence is unknown here** until a reference is read. A
  wrong guess leaves core 1 stopped, which is safe, or running from a
  wrong address, which the trap report should show.
- **The hosted lock held across a flash save** blocks core 1's `Os.*`
  calls for the save's length. With 5.4 core 1 is stopped then anyway.
- **Cache state is per core for the first level.** `psram_code_written`
  invalidates through the ROM on the core that calls it. The kernel is
  written before core 1 starts, so core 1 begins with nothing stale; any
  later write of code (none today) would need both cores.
- **The runtime on two rv32 cores has run under QEMU, not on silicon**
  with this memory system. The ten-minute load in step 3 is the check.
- **The SDIO link already has an unexplained fault** (four-line writes
  fail their CRC). Nothing here changes how it is driven, but a second
  core changes timing around it.

## 9. Questions for the owner

1. Is step 1 alone (interrupts on one core) enough for what the board is
   for, or is the second core wanted for its own sake?
2. May a sparse ESP-IDF reference clone be downloaded again for the
   core-start registers and the interrupt controller?
3. Should the first two-core kernel be allowed to ship without
   persistence (step 3), or wait for step 4?
4. Is the low-power core wanted for anything (a watchdog that resets a
   stuck kernel would fit it)? It is outside this proposal.
