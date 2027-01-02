# Actors for everything above the HAL (intent)

Kind: intent, 3 January 2027. Written against QOS `main` `f636b9e4` (merge of
#133) and the FP-RISC pin `05678455` (`fprisc.lock.json`). The status in §3
comes from a read-only review of `6aca6017`, the commit before #133. Between
the two, #133 changed only ESP32-P4 HAL files, `tests/`, `tools/build-esp32p4.sol`
and CI, and the FP-RISC pin and the GUI shell submodule (`1ef4a086`) did not
move. Nothing proposed here is built. Effort and risk are rough judgements,
not measurements.

Amended later on 3 January 2027, at Jack's direction that "the ESP32 P4
should also have something like it": the ESP32-P4 server kernel is in scope.
The changes are the two ESP32-P4 rows of the §2 table, "Kernels without a
namespace" in §2, the ESP32-P4 rows of §3, all of §4.7, steps P1 to P4 of
§5, the first non-goal, and questions 1, 8 and 9. The ESP32-P4 text was read
from `main` `f636b9e4` (`hal/esp32p4/kernel.c`, `hal/os/os.c`,
`hal/esp32p4/README.md`); nothing in it was measured for this page.

Jack's direction, 3 January 2027: "For everything on top of the HAL it should
just use actors, so the sound and everything else should use the exact same
symmetric actor system, meaning to benefit from WCET analysis as well and
scheduling priorities if you do need it for things like services."

Related:
[architectural constitution](2026-12-15-QOS-ARCHITECTURAL-CONSTITUTION.md)
(actors, URL files and `.qa` packages; step 4 routes clock, logs, compilation
and audio through owners),
[typed actor handles](2026-12-13-TYPED-ACTOR-HANDLES.md),
[driver capabilities intent](2026-12-04-DRIVER-CAPABILITIES-INTENT.md),
[system profiles intent](2026-12-25-SYSTEM-PROFILES-INTENT.md),
[sound](2026-09-04-SOUND.md),
[scheduler notes](2026-08-26-SCHEDULER.txt),
[26 December inefficiency review](2026-12-26-QOS-INEFFICIENCY-REPORT.md),
[27 December correctness review](2026-12-27-QOS-CORRECTNESS-REVIEW.md),
[ESP32-P4 two cores](2027-01-01-ESP32-P4-TWO-CORES-PROPOSAL.md),
[WCET and type-level suggestions](2026-12-24-WCET-TYPELEVEL-SUGGESTIONS.md).

## 0. In one paragraph

Everything above the HAL runs as an actor of the one FP-RISC actor system:
kernel services, drivers written above the HAL, apps, and loaded processes,
all with typed messages, the same mailboxes and the same scheduler. Below the
HAL, the host and the boards may keep their own threads and workers, but they
reach QOS code only through the actor that owns the device. Most of QOS is
already there. Sound is the clear exception: apps call `sndPlay` and
`sndMusic` directly. Logs, compilation and a clock fallback are direct
primitive calls too, and several actors poll or sleep on a timer. Scheduling
priorities exist inside the runtime but no QOS code can set them, and WCET
analysis cannot yet bound an actor handler. This page fixes the rule, the
boundary, and an ordered rollout.

## 1. The rule

1. **One actor system above the HAL.** Services, drivers written in FP-RISC
   above the HAL, apps and loaded processes are actors of the FP-RISC runtime.
   They are created, addressed, scheduled and stopped the same way, and they
   talk with typed messages (`std/typedactor`: `Actor q`, `Self q`, `Reply r`).
2. **Symmetric.** A service does not get a private channel because it is a
   service, and an app does not get a direct device call because it is an app.
   A loaded process's actors are scheduled by the same scheduler as System.qa's
   own, as they are today.
3. **Endpoints are actor-owned resources.** A URL names a resource an actor
   owns (`programs/mods/ep.fpr`). The namespace introduces client and owner;
   after that they exchange typed endpoint messages directly. An endpoint is
   not a second IPC mechanism, and a new service adds an owner, not a primitive.
4. **Direct calls to devices or runtime services stay inside the owner.**
   Code above the HAL asks the owner with a message. The owner may call the
   HAL primitive.
5. **Pure computation and local helpers stay ordinary functions**
   (constitution, rule 1). The rule is about concurrency, ownership and access
   to resources, not about turning every call into a message.
6. **Priorities and WCET are properties of actors.** A service that needs
   priority asks for it as an actor scheduling property, and a handler is the
   unit a WCET bound would describe. Both need every piece of work above the
   HAL to be an actor turn, which is why the rule comes first.

## 2. Below the HAL, and the boundary

These may keep their own threads, workers or pinning. They are part of the
HAL or the host, not of the actor system:

| Below the HAL | Where | Why it is there |
|---|---|---|
| Sound mixer thread | `hal/unix/snd_raw.c:363`; on macOS the AudioQueue callback mixes instead | Feeds the audio device at its own rate |
| GL context thread binding | `hal/unix/gfx.c:153` (`boundTid`); the graphics owner is pinned to hart 0 (`programs/mods/glsvc.fpr:13-15, 24-25`) | A GL context belongs to one thread |
| Host disk worker | `hal/unix/blk_raw.c:500` | Host file I/O off the hart threads |
| Host compile worker | `qos/portable/compile.c:245` | Talks to the host compiler daemon |
| Shutdown watcher | `qos/portable/host.c:637` | Enforces the shutdown deadline even when every hart is busy |
| Hart threads | `qos/portable/host.c:689` | The scheduler's own harts |
| ESP32-P4 second-core worker (`P4_NETWORK=worker` only) | `hal/esp32p4/network-worker.inc` | Experimental network worker with a synchronous mailbox (30 s stall stop, `:11`). RAM only. In `P4_NETWORK=smp` there is no such worker: both fast cores are ordinary harts of the runtime (§4.7) |
| ESP32-P4 link, flash and LP core drivers | `hal/esp32p4/hosted.c`, `wifi.c`, `flash.c`, `core1.inc`, `lp/` | The SDIO link to the C6, flash operations with the other hart stalled, and the LP core's own program. The network stack and file layer above them are *not* in this row: see §4.7 |
| Runtime memory actor | FP-RISC runtime | Runtime internal; admitted ahead of the backlog (`prio`) |

**Boundary contract.**

- A HAL device or host facility is reached from above only by the actor that
  owns it. That owner is an ordinary actor: typed mailbox, same scheduler,
  eligible for priorities and, later, for WCET bounds.
- The HAL may deliver events to its owner as messages, as the UART already
  does: a receive interrupt arrives as a bare Int in the UART actor's mailbox
  (`programs/mods/uart.fpr:26-29`, `Sys.irqBind` at `:185`). Timer.qa is bound
  the same way.
- A HAL thread does not call into QOS code except by sending to the owner,
  and an actor above the HAL does not start threads or call a device
  primitive directly.
- Where a host facility has no interrupt (Portable has no PLIC for the UART,
  `uart.fpr:32`), the owner may poll inside its own turns, but the clients
  above it still only send messages.

**Kernels without a namespace.** The rule does not depend on URLs. A
kernel that has no namespace (the ESP32-P4 server kernel, whose program is
one hosted server) still has owners: an owner is then an actor started at
boot and handed to its clients by the kernel's start-up code, as a typed
handle, and "claims `/services/x`" reads "is the one actor that holds x".
Everything else in §1 and in this contract holds unchanged. If such a
kernel later gains the namespace, its owners claim their URLs and the
handles are found by name.

## 3. Current status

Most of QOS above the HAL is already on the one actor system. The namespace,
UART, Timer.qa, block, storage and Files, graphics, the network owner, the
lifecycle admin, the GUI shell with its input, port, pane-job and session
actors, app sessions and workers, and loaded processes are all actors. 46
non-test QOS files import `std/typedactor` and 49 import `std/actor`.

Where it is not yet symmetric:

| Area | Today | Where |
|---|---|---|
| Sound | `sfx` folds `sndPlay` over a riff; games pass a `sound` callback that `std/game` calls inline; `gamerun` passes `sndMusic` directly; the native runner's `sfx` defines its own `sndPlay` over `gamehost` | `programs/mods/sfx.fpr:10,36`, `programs/mods/gamerun.fpr:79`, pinned `std/game.fpr:503-504`, `native/mods/sfx.fpr:29`, `native/gamehost.c:68-71` |
| Logs | `logActor` wraps `Sys.logAt`, but several modules call `Sys.logAt` directly, and app `Logs` jobs read `Sys.logSnap` directly | `programs/mods/qsys.fpr:121-128`, `graphics.fpr:284`, `appsession.fpr:81`, `qlog.fpr:389`, `appjobs.fpr:45-46` |
| Compilation | `Sys.compile` called directly from app jobs | `programs/mods/appjobs.fpr:67`, `std/compile.fpr` |
| Clock | `/services/clock` is an endpoint, but app `Clock` jobs fall back to `Sys.uptimeMs` when there is no namespace | `programs/mods/qsys.fpr:850`, `programs/mods/appjobs.fpr:588-594` |
| Storage trampoline | `Sys.storeReq` is a synchronous C call into the store; only tests use it | `qos/native/proc_entry.c:250-268`, `loader/process.c:140` |
| Polling and timed sleeps inside actors | See §4.4 | |
| Priorities | `prio` and `weight` exist in the runtime; nothing above it can set them | §4.3 |
| Supervision | `Sys.alive` checks and watcher actors; no restarts | §4.5 |
| Handle casts | Five unchecked casts gathered in `std/casts.fpr`, trusted and marked "to review" | `core/trusted-modules.txt` |
| ESP32-P4: sockets and files | Any actor of the program calls the `Os.*` primitives, which are C calls straight into the descriptor table, the network stack and the file layer; with two harts every such call takes one kernel lock | `hal/os/os.c:27-48`, `hal/net/net.c`, `hal/os/ramfs.c`, `hal/esp32p4/kernel.c:224-300` |
| ESP32-P4: the link | Polled: from the idle hook, and with two harts also from the scheduler between actors at most once a millisecond; no device interrupts | `hal/esp32p4/kernel.c:346-366` |
| ESP32-P4: saves to flash | Started from the link poll (`p4_writeback`), inside whichever hart got there, the other hart stalled for each operation | `hal/esp32p4/kernel.c:140-146`, `hal/os/ramfs.c`, `hal/esp32p4/core1.inc` |
| ESP32-P4: LP core | Its reports (heartbeats, seconds, button presses) go to the UART; the program cannot read them | `hal/esp32p4/lp/`, README "Reset, seconds, a light and a button" |

What is already symmetric on the ESP32-P4: the program itself. Logbook's
sessions are actors of the same FP-RISC runtime as everywhere else, in
`P4_NETWORK=smp` both fast cores are that runtime's harts, and a ready
descriptor reaches the waiting actor through the runtime's interrupt path
(`hal_irq_claim` answers from the descriptor watcher,
`kernel.c:352-370`), which is the UART's pattern in §2.

## 4. Design

### 4.1 Audio owner

- One audio actor owns the sound device. It claims `/services/audio`, with a
  session at `/services/audio/session` as the constitution's example sketches:
  a client opens the session once, then sends typed commands to the owner.
- Proposed session messages, to be settled in review: play one tone
  `(wave, f0, f1, ms, vol, delay)`, play a riff (a list of tones), start or
  stop music (path and volume), stop all, and status (voices in use, dropped
  tones). Each request carries its `Reply`. Fire-and-forget cues can be plain
  sends; a client that needs to know whether a tone was dropped asks.
- The owner calls `sndPlay` / `sndMusic` (Portable) or the audio class
  `audTone` (`core/foreign.fpr:70`) where a board has one. The mixer thread
  stays in the HAL.
- `programs/mods/sfx.fpr` keeps its riffs as data, and its `play` sends them
  to the session instead of calling `sndPlay`. `gamerun` gives `std/game` a
  `sound` callback that sends to the session, so games do not change.
  `native/mods/sfx.fpr` follows the same route through the native host.
- Grants decide who may open a session. A client that ends releases its
  session; the owner notices with the same liveness checks other owners use.
- Profiles without sound answer an explicit "unsupported" rather than
  dropping silently. Today `sndPlay` returns -1 when a tone is dropped.

### 4.2 Log, compile and clock owners

This is constitution step 4, "Route clock, logs, compilation and audio
through owners".

- **Logs.** `logActor` (or a log owner claimed in the namespace) becomes the
  only writer and reader of the severity rings. Modules that call
  `Sys.logAt` directly send to it instead, and the app `Logs` job reads
  through it. `print` to the console is a separate question (open question 5).
- **Compilation.** A compile owner wraps `Sys.compile` and the host compile
  worker. Clients send a compile request with a deadline and receive the
  assembly or the diagnostics. Grants decide who may compile.
- **Clock.** `/services/clock` is the only way to read uptime from above the
  HAL. The `Clock` job's fallback to `Sys.uptimeMs` goes away, or is kept
  only inside the clock owner.
- For each, compare units, ordering, filters and failure results between the
  direct call and the owner before retiring the direct call, as step 4's
  acceptance asks.

### 4.3 Priorities for services

What the runtime has (pinned FP-RISC):

- `prio`: a flag on an actor. An actor with `prio` is admitted in the aged
  tier, ahead of ordinary actors (`runtime/actors_sched.inc:290-294`). New
  actors start with `prio = 0` (`runtime/actors_api.inc:87`); only the memory
  actor sets it (`runtime/actors_sys.inc:583`).
- `weight`: the share in the default tier's weighted random pick
  (`actors_sched.inc:311-315`). Every actor starts at 1 (`actors_api.inc:88`).
  The runtime registers `schedSetWeight` (`runtime/actors_sys.inc:78`), but the
  compiler's builtin table lists only `schedTau`, `schedSetTau`,
  `schedMaxWait` and `schedSteals` (`compiler/Infer/Builtins.hs:452-455`).
- Aging: an actor that waited more than `FPR_TAU` (64) admissions joins the
  aged tier, oldest first. The scheduler comment states the bound
  "Wait(a) <= tau + (#earlier-stamped actors) * T_slot" (`actors_sched.inc:9-10`).

Proposal:

- A small checked API, for example a scheduling class per actor: `Normal`,
  `Weighted n`, `Priority`. Names are open.
- Setting a class is a grant, given at boot or by a supervisor, not something
  any actor can do to itself or to others.
- `Weighted n` maps to `weight`: it changes the share among actors that are
  not aged, and does not change the aged-tier bound.
- `Priority` maps to `prio`: the actor is admitted ahead of ordinary actors.
  A priority actor that stays ready can delay ordinary actors, so the bound
  for ordinary actors then also depends on how much priority work arrives.
  Priority should therefore be limited to actors whose turns are short and
  bounded, and the number of priority actors should be limited. Whether
  priority actors are aged among themselves, and how starvation of ordinary
  actors is prevented, is open question 2.
- FP-RISC change required: declare the setter (or setters) as builtins with
  typed arguments, decide who may call them, and document the effect on the
  admission bound. QOS then wraps it in the checked API.

### 4.4 Polling replaced by interrupt- or message-driven wakes

Each site below is an actor that polls or sleeps on a timer instead of
waiting for a message or an event. The aim is that the actor waits on its
mailbox, or on a deadline receive, until something happens.

| Site | Today | Direction |
|---|---|---|
| GUI input | The shell tick is 16.7 ms (`external/qos-guishell/src/guishell.fpr:857`); the input actor answers `Poll` by asking graphics, which calls `inputPoll` (`guishell.fpr:792-796`, `programs/mods/glsvc.fpr:56`) | Have the host deliver input as a message to the input actor or graphics owner; keep ticks only for animation |
| FPRLive acceptor | Idle turns pause and sleep 100 µs (`programs/mods/fprlive.fpr:505`) | Wait on the socket readiness as a message, where the host can deliver it |
| Network owner | Polls every 1 ms while pumping frames (`std/net.fpr:107-117`) | Wake on receive interrupts or completion messages |
| Keyboard on Portable | Polls the UART every 20 ms between deadline receives (`programs/mods/sysep.fpr:262-264`) | Needs a host event; otherwise keep the deadline receive |
| System.qa launcher | Polls `/services/keyboard/poll` and sleeps 20 ms (`programs/system.fpr:831-838`) | Use the held read on `/services/keyboard` |
| Lifecycle admin | Wakes every 25 ms to check the host shutdown flag (`std/lifecycle.fpr:90`) | Have the shutdown watcher send a message |
| Block owner | Falls back to 100 µs sleeps when `blkWaitInbox` is unavailable (`std/blockio.fpr:113`) | Keep the parked wait everywhere it can be had |
| Foreground SDK loop | Sleeps 20 ms on idle (`sdk/native/qos/foreground.fpr:67`) | Wait on input with a deadline |
| Spectre MPU handoff | Sleeps 20 ms while waiting for the shell to end (`bsp/spectre-mpu/handoff.fpr:52`) | Wait for the end as a message |
| LiveView | Sleeps 2 ms when idle (`programs/mods/liveview.fpr:254`) | Wait on its port |
| Reload watchers | `std/devreload.fpr:34` and `std/qpublication.fpr:145` sleep 300 ms between checks | Wait on a change message where the publisher can send one |

App sessions and workers already park with `Sys.waitInbox` and sleep 16 ms
only as a fallback (`programs/mods/appsession.fpr:46-48`,
`programs/mods/appjobs.fpr:160-161`). `placement.fpr:44` waits for images with
bounded retries. These are lower priority.

### 4.5 Supervision

- `std/supervisor` starts children again when they die, within a budget,
  with `OneForOne`, `OneForAll` or `RestForOne`, and gives up by name when
  the budget is spent. Other actors reach a restarted child through
  `lookup`, because a restart gives a new handle.
- Proposal: decide per service whether it restarts. Owners claimed in the
  namespace would be restarted by a supervisor, which re-claims their URLs;
  clients holding an old session see the owner end and open again. Nothing is
  replayed.
- Services that must not restart (for example storage mid-write) fail and
  report instead.
- Open question 3 asks which services restart.

### 4.6 WCET for handlers: goal and prerequisites

Goal: a message handler above the HAL can be given a worst-case bound, and
together with the scheduler's admission bound that gives a bound on how long
a message waits and takes to handle.

Prerequisites, all in FP-RISC:

1. **Actor primitives and `Sys.loop` priced.** The 10 December WCET review
   lists `sendFrozen`, `myself` and `Sys.loop` as opaque in the cost model,
   and says actors beyond those were not probed. Actor turns in QOS are
   mostly `Sys.loop`.
2. **Allocation bounds.** `fpr wcet` reports anything that reaches the
   allocator as UNBOUNDED, including lists and records. Messages, replies and
   state updates allocate. Bounded `Static` mailboxes and fixed heaps
   (`spawnWithHeap`) may help, but the allocator itself needs a bound.
3. **64-bit targets.** `fpr wcet` compiles for RV32 only, with RV32IMAC
   manifests. QOS's main targets include x86-64 Portable and RV64 native.
4. **Bounded sends.** `send` may be refused when a mailbox is full, and
   `sendSure` retries while it is full with no bound on tries. A handler
   bound needs either bounded `Static` mailboxes with a stated refusal
   policy or deadline forms such as `sendSureUntil`.
5. **Blocking outside the handler.** Mailbox waits, admission delay and fuel
   preemption are outside the cost model; the admission bound covers waiting
   separately.

This page does not design WCET analysis. It only records that the actor rule
is what makes handler WCET possible later.

### 4.7 ESP32-P4 server kernel

The server kernel (`hal/esp32p4`, `tools/build-esp32p4.sol`) runs one
program written for a hosted machine, over `hal/os` and `hal/net`. There
is no System.qa, no namespace and no loader. The program is already all
actors (§3). What this section moves is the layer the program calls.

**Where the HAL line falls.** The drivers are below it: the SDIO link and
Wi-Fi control (`hosted.c`, `wifi.c`), flash operations and the stalling of
the other hart (`flash.c`, `core1.inc`), the clock, the UART, the LP core's
program. The network stack (`hal/net`), the descriptor table and watcher
(`hal/os/os.c`) and the file layer with its snapshots (`hal/os/ramfs.c`,
`store.inc`) are above it in what they do, though they live under `hal/`
and are written in C. They are the part that is not an actor today.

**Owners.**

| Owner | Holds | Clients send | Today |
|---|---|---|---|
| Network | the stack, its connection tables, the link; the only caller of `osnet_poll` | listen, accept, read, write, close, each with its `Reply`; readiness comes back as a message | any actor enters the stack through `Os.*` under the kernel lock; the scheduler polls the link |
| Files | the file tree, the dirty flag, the two flash banks; the only caller of `p4_save` | open, read, append, sync, close | any actor enters `ramfs.c`; a save starts from the link poll |
| Time | the wall clock and SNTP state | now; SNTP answers arrive from the network owner | a primitive reads it; SNTP runs inside the stack's tick |
| Board monitor | the mailbox the LP core shares with the fast cores | subscribe to presses, alarms and resets; status | UART lines only |

The C stays. An owner is an FP-RISC actor whose turns call the same C
functions that exist now; what changes is that only the owner calls them.

**Hosted programs do not change.** Logbook and Inventory use the hosted
socket and file calls. Those names stay, as a small client library: each
call sends to the owner and waits for its reply. The program is built
against the library in place of the primitives. This is the same move as
`sfx.play` sending to the audio session in §4.1.

**What it buys.**

- *The kernel lock shrinks, then may go.* Today the lock is what makes
  one-hart C safe on two harts (`OS_KERNEL_LOCK`). An owner's mailbox does
  the same job: one actor runs the stack at a time, on whichever hart it is
  scheduled. The lock would be needed only where an owner and the
  scheduler's watcher claim touch the same tables, and not at all if the
  claim also becomes a message from the network owner.
- *Saves stop riding on the link poll.* The files owner saves in its own
  turn, after its own deadline receive. A long save then delays file
  clients and nothing else that is not stalled by the flash itself.
- *Priorities mean something here* (§4.3). The network owner is the one
  actor that must run while pages render. A class for it replaces the
  "between actors, at most once a millisecond" poll in the scheduler.
- *The link can wake its owner.* The poll exists because nothing
  interrupts. With a trap path for one source (the SDIO controller, or a
  timer to begin with), the HAL sends the owner a message, as the UART does
  (§2). Until then the owner polls inside its own deadline receive, which
  the boundary contract already allows.
- *The LP core becomes visible to the program.* A page can show "reset by
  the monitor 3 minutes ago", and a button can do something.

**What it may cost, and is not known.** Every socket call becomes a send
and a reply. A Logbook page is 92 to 125 kB written in pieces to a
connection with a 128 KiB buffer (README). The round trip between two actors
has been measured on other targets
([actor round trip](2026-11-09-ACTOR-ROUND-TRIP.md)) but not on this board,
and not across its two harts through PSRAM. Step P1 measures before
anything is moved. If the hop is too dear for bulk writes, the write path
can hand the owner a whole frozen buffer per call, which is one message a
page piece, not one a packet.

**Not proposed for this board.** The namespace, the loader, `.qa`
packages, a GUI. The network worker mode (`P4_NETWORK=worker`) stays below
the HAL as an experiment; if the network owner with a priority class does
its job, the worker mode can be retired, and that is question 9.

## 5. Rollout

| Step | Work | Acceptance | Effort (judgement) | Risk (judgement) |
|---|---|---|---|---|
| 1 | This intent, reviewed | Jack accepts, changes or drops the rule and the boundary | Small | Low |
| 2 | Audio owner and `/services/audio` | `sfx`, `gamerun` and native `sfx` reach sound only through the owner; a check finds no `sndPlay`/`sndMusic` call above the HAL outside the owner; cue timing, latency and underruns compared with the direct path on the WAV dump; denied grants refused; owner restart leaves clients with a clear error | Medium | Medium |
| 3 | Log, compile and clock owners | No direct `Sys.logAt`, `Sys.logSnap`, `Sys.compile` or `Sys.uptimeMs` above the HAL outside the owners; results match the direct calls | Medium | Low to medium |
| 4 | Checked priority API | FP-RISC exposes the setter; a service can be given a class by grant; tests show priority admission and that ordinary actors are still admitted under load | Medium | Medium |
| 5 | Polling to wakes | Each site in §4.4 either waits on a message or deadline receive, or records why it cannot; idle CPU compared before and after | Medium to large | Medium |
| 6 | Supervision | The chosen services restart within budget and re-claim their URLs; clients recover or get a clear error | Medium | Medium |
| 7 | Handler WCET | Only after the §4.6 prerequisites are met in FP-RISC | Large, mostly FP-RISC | High |

ESP32-P4 steps, in their own order (§4.7):

| Step | Work | Acceptance | Effort (judgement) | Risk (judgement) |
|---|---|---|---|---|
| P1 | Measure a typed request and reply between two actors on the board, same hart and across harts, and a page written through a stand-in owner that forwards to today's primitives | Numbers recorded beside the README's page times; a decision on per-call or per-buffer messages | Small | Low |
| P2 | Files owner: the only caller of the file layer and of saves; hosted file calls become the client library | Logbook unchanged in source; the add-then-reset check of 1 January passes on one and on two harts; no `p4_writeback` outside the owner; a save no longer runs from the link poll | Medium | Medium (flash) |
| P3 | Network owner: the only caller of the stack and `osnet_poll`; readiness as messages; time and SNTP behind it | Page times within an agreed margin of the README's at 1 to 16 clients; no TCP resends added; `hal_irq_claim` no longer polls the link; the kernel lock taken only where P3 records it is still needed | Large | Medium to high |
| P4 | Board monitor owner; a priority class for the network owner once step 4 exists | A page shows the LP core's press count and last reset reason; with the class, 16 clients no worse than with the scheduler's poll | Small to medium | Low |

Steps 2 and 3 can proceed independently of 4. P1 to P3 depend on none of
steps 2 to 6; P4's priority half waits for step 4. Step 5 depends on what each
host can deliver as an event.

## 6. Non-goals

- Changing the HAL's own threads, or the drivers below the line drawn in
  §4.7 (the SDIO link, flash operations, the LP core's program). The
  ESP32-P4's network stack and file layer are in scope (amended).
- Implementing WCET analysis or type-level changes.
- Turning pure functions or local helpers into actors.
- Changing process isolation for cooperative plugins in the GUI shell.
- Removing `Sys.storeReq` from tests.

## 7. Open questions for Jack

1. Is the boundary in §2 right? In particular, is the runtime memory actor
   accepted as below the HAL, and is the ESP32-P4 line in §4.7 right: drivers
   below, the network stack and file layer above although they are C under
   `hal/`?
2. For priorities: should services get `prio` (admitted ahead of others),
   `weight` (a larger share), or named classes? Who may grant a class, and
   how is starvation of ordinary actors prevented?
3. Which services should restart when they die, and which should fail and
   report?
4. Should audio sessions be fire-and-forget for cues, or should every cue get
   a reply saying whether it was played or dropped?
5. Should `print` to the console go through the UART or log owner as well,
   or stay a direct call?
6. Should the remaining builtin spellings (`spawn`, `send`, `receive`,
   `kill`) be moved to the typed wrappers as part of this work, or left alone?
7. Is the rollout order right, with sound first?
8. On the ESP32-P4, should hosted programs keep their socket and file calls
   (a client library over the owners, §4.7), or be rewritten to talk to the
   owners directly? Recommended: keep the calls; the same Logbook source
   runs on the Mac and the board.
9. Should `P4_NETWORK=worker` be retired once a network owner with a
   priority class exists, or kept as a separate experiment?
