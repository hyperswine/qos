# ESP32-P4 server cores and LP management processor

First proposed on 1 January 2027 against QOS `12022eeb` and FP-RISC
`05678455`. Updated 2 January after testing M0–M3 on the Function EV board
(chip revision 1.3). Sections 1–4 describe the starting point. Section 7
records the RAM experiments. Section 8 covers the dedicated LP supervisor.
M4–M6 remain proposals.

Intent: decide whether and in what order to use the ESP32-P4's second
high-performance core for the server kernel of `hal/esp32p4`, what has to
change for that to be correct, and what is cheaper if the aim is only
that several browsers are answered promptly.

## 1. The original symptom

Measured, Logbook booted from flash, one entry in its store, fetched by
name from a Mac on the same Wi-Fi:

| | |
|---|---|
| Ping | 5-7 ms |
| The first page (91,857 bytes), five fetches one after another | first byte 0.36 s, whole 0.44 s |
| Eight fetches at once | one in 0.45 s, the other seven in 3.47-3.60 s each |

Seven completions clustered near 3.5 s. Opening packets delayed or
retransmitted by the client are one hypothesis. Serial work can also
cluster completions if actors render several pages before the scheduler
services ACKs and transmits queued data. Completion times alone cannot
distinguish these. The original flash experiment had no packet trace.

Two possible contributors are visible in the source.

- **One core.** `tools/build-esp32p4.sol` builds the runtime with
  `-DFPR_NHARTS=1` (`hal/spectre/actors/spectre-build.sol`, `flagsAt`),
  and `hal/esp32p4/start.S` parks every hart but 0.
- **Nothing interrupts.** `kernel.c` services the Wi-Fi link from the
  scheduler's idle hook (`hal_wfi` calls `osnet_poll`) and from
  explicit Os.poll calls. Individual socket operations can drive TCP output
  but do not drain the C6. While an actor renders, nobody
  reads frames from the C6.

## 2. What the chip has

- Two high-performance cores, rv32imafc. The configured HP clock is 360 MHz
  (`clock.c`).
- One low-power core with 32 KiB of dedicated SRAM. The management
  program targets RV32IMC with Zicsr. It measures its timer against the
  HP timebase at boot. This does not measure CPU frequency.
- Both fast cores share the 32 MiB PSRAM through one bus at 200 MHz, a
  256 KiB second-level cache (the size this board works at, README) and
  one path to the C6.

## 3. Existing runtime support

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

## 4. Single-core assumptions at the baseline

These paths require explicit ownership or synchronization before SMP.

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

### 5.1 Separate link service from application execution

Keep the FP-RISC runtime at one logical hart on physical core 0. This preserves
the current boot ABI, descriptor ownership and watcher. Give physical core 1
the network work. Compare identical RAM workloads with and without the
second core. A dedicated worker can improve link latency even if rendering
remains serial. It may also cost CPU time in handoffs and PSRAM contention.

Do not call osnet_poll in a timer interrupt. It reaches p4_writeback, Wi-Fi
rejoin, and net_input → conn_open → buddy_alloc. An interrupt could reenter
the interrupted allocator. Guarding Os.* alone cannot prevent that. If a
timer becomes necessary, let it signal work only. Bound receive work per
turn and run retries and writes separately. Preserve partial Wi-Fi messages.

Use a single owner for the C6, TCP tables and random generator, with a
bounded handoff for socket operations. Keep actor buffers alive until
completion. Never let a second core call the one-hart runtime allocator.
Avoid a recursive lock around Os.poll → osnet_poll → p4_writeback.
Account for SYSTIMER's shared snapshot register and console ownership.

### 5.2 Qualify the second core before trusting it

Verify start registers, stall state and ROM entry for this revision. Give
core 1 its own stack and trap setup without clearing the live BSS. Check
cold and repeated RAM starts, hart IDs, cross-core visibility, contended
word atomics and timeouts on the memory actually used. Inspect disassembly.
ISA support alone cannot qualify the PSRAM path. Never continue single-core
after a timeout with a potentially live second owner.

### 5.3 Later SMP and persistence

M4 must explicitly select IRQ ownership. actors_chan.inc assigns the last
live hart and actors_sched.inc gates irq_drain on that selection. Simply
setting FPR_NHARTS=2 moves the watcher to hart 1. Remove the single-hart
atomic shim for SMP, audit compiler helpers, and specify lock order and
ownership for every item in section 4. Test actors migrating across cores.

M5 routes all flash operations through core 0, including sync and close
(rf_checkpoint) as well as delayed writeback. The loader has one shared
flash stack. Park the peer with a generation-tagged handshake, dedicated
internal code, data and stack, and safe interrupt state on both cores.
Abort before cache suspension on timeout. Resume only after caches are
restored. Test failed saves, repeated parks and recovery after reset.
See [Espressif flash concurrency](https://docs.espressif.com/projects/esp-idf/en/stable/esp32p4/api-reference/peripherals/spi_flash/spi_flash_concurrency.html).
Keep dual-core builds RAM-only until this is qualified.

## 6. Milestones and gates

| Step | Work | Evidence |
|---|---|---|
| M0 | Instrument single-core service | Separate TCP connect, first byte and completion. Compare poll gaps, SYNs, retransmits and allocation failures. Do not infer lost SYNs from total duration. |
| M1 | Bound receive turns, separate retry and writeback | Regression checks for backlog, idle, errors and delayed saves |
| M2 | Start and qualify core 1 | Three successful starts, shared-memory checks and bounded failure paths |
| M3 | Dedicated network worker | Compare both apps with matching single-core settings. Check whole responses, transport latency during rendering and regressions. |
| M4 | Full actor SMP | Correctness under migration and demonstrable parallel work |
| M5 | Coordinated persistent storage | Ten save and reboot cycles under load plus failed parking and recovery |
| M6 | Reliability and tuning | Sustained load, power and memory across all modes |

M0–M3 are the current scope. Use 1, 2, 4, 8 and 16 clients, synchronized
starts and identical empty stores. Separate fresh connections and reuse
where supported. Record status, bytes, failures, wall throughput and tail
latency. A 3.6 s last completion alone already matches the baseline and
cannot demonstrate an improvement. Use a packet trace or correlated
server events for claims about packet loss. Separate time to first byte
from actual render time. Report limitations and keep the default unchanged
unless performance and correctness justify promotion.

## 7. Hardware results, 2 January

The server still has one application hart. Keep the worker experimental.
It gives the network time to respond during long computations. Applications
that need persistent storage must continue using the single-core kernel.
There is no evidence yet for a twofold increase in application throughput.

### What ran

- Function EV, 360 MHz, 32 MiB PSRAM at 200 MHz, one-bit SDIO, Wi-Fi.
  Booted via qhost p4load without touching the flash image. Logbook
  `63c4d97`, Inventory `2164e4a`, empty RAM stores, 131072-byte TX
  buffers. Inventory used --store=inventory.log because data/ does not
  exist on a fresh RAM disk. The January 1 flash measurements use
  different data and are not this experiment's control.
- M0/M1 measured fresh connections from a Mac to the board IP. The host
  started threads at a barrier and timed connect, first response byte
  and complete body with a monotonic clock. One burst per size, 1.2 s
  between bursts. Validate HTTP 200, response framing and body length.
  A warm connection probe found the server closed the connection after
  the first page. No reuse times are claimed. The single-core control
  includes instrumentation and the same eight-frame receive budget.
- M2 used the locally installed Espressif Arduino P4 ES 3.3.7 hw_ver1
  register headers, cpu_utility_ll.h and esp32p4.rom.ld. Three consecutive
  UART reloads passed the hart-ID, challenge/response and 2 × 50,000
  shared PSRAM increments. Disassembly showed amoadd.w and amoswap.w.aq.
  These are warm starts and a test of this memory path only. The ROM
  enters the kernel from hardware reset with a separate 32 KiB PSRAM
  stack for core 1. No flash-safe internal stack is claimed.
- M3 uses a single outstanding synchronous mailbox with release/acquire
  ordering. Core 0 can render without waiting for Wi-Fi. Socket calls
  still wait for a worker turn, including during reconnect. On a worker
  timeout it stops instead of returning a buffer still borrowed by the
  worker. The worker has a dedicated pool for 20 full sockets and 64
  small allocations. Including stack, the worker costs about 2721 KiB
  of heap. The receive budget bounds frame count, not elapsed time.

### Admission control

With no limit on accepted sockets, Logbook returned 31/31 whole pages.
Inventory returned 1/1, 2/2, 4/4, 6/8 and 10/16. Its UART logged actor
heap exhaustion while the network allocator reported zero refusals.
The missing requests timed out. A limit of three open application
connections per listener let both applications finish all five bursts.
This is a separate option from the network worker. A long-lived client
can occupy one of these slots indefinitely.

### Timed bursts

Maximum individual completion time in milliseconds, with three application
slots per listener. Each column covers a separate burst. Both modes served
all 31 requests for each app, with HTTP 200 and the expected body length.

| Application | Mode | 1 | 2 | 4 | 8 | 16 |
|---|---|---:|---:|---:|---:|---:|
| Logbook | single | 332 | 632 | 1251 | 2562 | 6549 |
| Logbook | worker | 331 | 637 | 1250 | 2509 | 5016 |
| Inventory | single | 606 | 1129 | 2418 | 4913 | 9309 |
| Inventory | worker | 606 | 1185 | 2301 | 4609 | 9262 |

With eight simultaneous starts, the slowest connect was about 86 ms.
Maximum time to first byte was 2114 versus 2451 ms for Logbook and
4279 versus 4504 ms for Inventory (single versus worker). Faster link service did
not guarantee earlier first bytes. Both applications still render on
one core. Logbook bodies were 91,857 bytes and Inventory 148,349 bytes.

Across the five bursts, the largest observed service gap fell from
2103 to 41 ms for Logbook and from 1468 to 49 ms for Inventory. TCP
retransmission counters went from 38 to 0 and from 32 to 6 respectively.
In each case the stack saw 31 SYNs, 31 opens, no duplicate SYNs in
SYN_RCVD and no network allocation failures. The evidence favors delayed
network service after connection establishment in these runs. It cannot
rule out losses upstream of the C6 or explain every original flash fetch.

### Connection arriving during a page request

Open a fresh connection, send GET /, wait 80 ms, time a second TCP
connect, close the probe and drain the page. Five sequential trials per
configuration. The table reports milliseconds.

| App | Mode | Five connect times | Median |
|---|---|---|---:|
| Logbook | single | 177.2, 167.8, 167.9, 175.6, 169.8 | 169.8 |
| Logbook | worker | 13.1, 5.5, 4.8, 5.7, 4.5 | 5.5 |
| Inventory | single | 398.2, 391.6, 395.1, 388.5, 394.1 | 394.1 |
| Inventory | worker | 30.4, 24.2, 9.4, 4.9, 10.9 | 10.9 |

These short LAN runs are exploratory. Client scheduling, Wi-Fi and TCP
backoff vary. No packet capture, cold power-cycle qualification, sustained
load, flash concurrency or power measurement was performed. These are
client timings, not measurements of the render function. The benchmark
in tools/p4-bench.sol repeats the fresh transfer check with parallel curl.
Both worker builds also passed all 31 curl transfers each. A second
single-core Inventory sweep with curl passed 31/31. The 16-client times
were 9.18 s single and 9.29 s worker for Inventory, reversing the small
difference in the first run. Treat its saturated throughput as similar.
The final reset returned to flash Logbook, HTTP 200 and the original
123294-byte page. This is a smoke check, not a persistence test.

The host tests cover bounded receive and split fragments, mailbox buffer
visibility and pool exhaustion, admission, retransmissions, timers, entropy
and 44 simulated interrupted snapshots. See hal/esp32p4/README.md to rerun.

## 8. Dedicated LP management processor

Use the third processor for health monitoring even when the two application
processors are busy. Keep the manager independent of the FP-RISC actor
scheduler, allocator, PSRAM, network and flash. The server remains a
single-hart runtime on HP0 with a network worker on HP1. Management is
opt-in on the revision 1.3 RAM build. This is separate from the M4 SMP work.

### Contract

- HP0 publishes progress when the scheduler checks a watcher or enters
  its idle hook. HP1 publishes progress on network worker turns and mirrors
  the stack's RX and TX frame totals. Neither heartbeat is timer-driven.
  Zero means that the producer has not yet armed. A core that fails before
  the first beat is outside this watchdog's coverage.
- [manager.fpr](../hal/esp32p4/lp/manager.fpr) runs as a separate
  bare-metal Builtin program. Every nominal 10 ms it compares the two
  progress words to their previous samples. It tracks each age, peak and
  stall count. At 300 consecutive unchanged samples the age saturates and
  the count advances once. A new heartbeat clears the live alarm and
  rearms detection. Trips wrap at a million. Long legitimate work can
  also cross the threshold. This watchdog reports loss of progress and
  does not reset the machine or interrupt flash.
- The [LP bridge](../hal/esp32p4/lp/bridge.c) supplies the LP timer and
  word access. HP measures 100 ms of LP timer ticks before releasing the
  sampling loop. Unsigned elapsed time handles rollover. The initial
  cycle-counter probe did not advance. The manager busy-waits, so no
  energy saving is claimed.
- The LP uses 0x50108000 through 0x5010f7ff for image, private heap,
  runtime and stack. The tested link has 11,068 bytes of code, 9,724
  bytes of BSS and 9,928 bytes remaining before alignment for the stack.
  The linker enforces at least 4 KiB. A 21-word mailbox at 0x5010f800
  ends before the ROM area at 0x5010fa80. There are no shared pointers.
  The LP publishes with an odd/even version and fences. A sample reflects
  separate observations of the HP producers, not a simultaneous latch.
- HP0 reports snapshots on UART about every five seconds and detects
  a stale LP tick. If HP0 itself stops, LP recording continues but
  UART reporting waits for HP0 recovery. Power loss discards the history.

### Board qualification

Loading through the LP ROM let the supervisor run but broke C6 traffic.
In a small A/B probe the first hosted start passed before LP launch and
both following attempts failed at step 18 with RAW 0x8024 and DMA 0x102.
Directing the LP reset vector to the SRAM entry instead gave three
successful starts in the same sequence. The exact ROM side effect remains
unknown. The HP kernel loads this vector only after initializing the image.

The direct-boot self-test stopped HP0 for 3.4 s while HP1 ran, then
paused HP1 for 3.4 s while HP0 ran. Both alarms reached age 300, cleared
on progress and retained one trip each. The server then joined Wi-Fi
and completed all 31 fresh Logbook GETs. The LP sampled 1,993 times
between reports roughly 20 s apart. The final sample of that interval
showed 982 received and 2,148 sent frames.

In normal monitor mode, two fresh-connection sweeps completed 62/62
Logbook GETs (HTTP 200, 91,857 bytes each) at concurrency 1, 2, 4, 8 and 16.
Through tick 4,187 neither watchdog tripped. Peak ages were seven samples
for the scheduler and four for networking (about 70 and 40 ms). The last
report counted 1,906 received and 4,592 sent frames. A separate HTTP
connection-reuse probe failed when the warm connection closed or failed.
That is the server's design, not a transport fault: std/live answers
every page with `connection: close` and ends the connection, so a client
that expects to reuse it finds it closed (checked 2 January 2027).
These results cover short runs with fresh connections only. After the RAM
trial, the original flash installation served Logbook again (HTTP 200,
123,294 bytes).

The RV32 QEMU fixture runs the same FP-RISC policy for 20,000 samples
with simulated inputs. It checks unarmed startup, threshold boundaries,
saturation, repeat trips after recovery, separate network and scheduler
stalls, heartbeat rollover, versioning and telemetry. The real board
qualifies the timer, memory mapping and handoff. See the
[run instructions](../hal/esp32p4/README.md#lp-management-processor).

### 2 January 2027: after the review fixes

Same board, Logbook, 91,857 bytes, accept limit 3, two sweeps each.
Worst first byte / worst whole page in milliseconds.

| Clients | Single core | Worker with LP monitor |
|---|---|---|
| 1 | 258-263 / 313-320 | 263-278 / 324-350 |
| 2 | 529-531 / 634-637 | 546-583 / 629-648 |
| 4 | 1044-1056 / 1243-1249 | 1188-1216 / 1246-1274 |
| 8 | 2108-2132 / 2535-7057 | 2443-2472 / 2505-2546 |
| 16 | 6237-6299 / 6536-6566 | 4938-4976 / 5003-5040 |

Single core resent 68 segments over a run and the worker none. The
worker is still later to the first byte up to 8 clients and ahead at 16.
No watchdog trip or stop in either worker run; the first join no longer
registers on the network heartbeat (peak 3-4 samples). The self-test
build still reports both stalls and both recoveries. A repeat of the
single-core sweep later the same day had slow outliers at 4, 8 and 16
clients, so differences of a few hundred milliseconds are within noise.
Not run: a Wi-Fi outage during service.

The same day M4 was started: `P4_NETWORK=smp` runs the runtime on both
HP cores behind one kernel lock. Pages at 2 to 16 clients took about half
the one-core time (16 clients: 3.0 s against 6.5 s), with no resends. The
table and the limits are in hal/esp32p4/README.md.

Next consider an independent notification channel and a reset policy only
after defining recovery budgets for long renders, reconnects and saves.
Require a reset-loop limit, a retained reason and a verified safe fallback
before enabling autonomous recovery.

## 9. Open questions

Does connection latency justify dedicating a core? Can application work
overlap enough to justify M4? What memory budget should socket buffers
have? The SDIO four-line write fault is found (hal/esp32p4/README.md).
Retain the one-core persistent build until flash coordination is qualified.
