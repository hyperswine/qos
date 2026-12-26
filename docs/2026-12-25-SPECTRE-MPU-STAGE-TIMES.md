# Where a Spectre-MPU desktop event spends its time

Kind: measurement. Follows
[Making the Spectre-MPU desktop respond](2026-12-22-SPECTRE-MPU-SPEED.md) and
the [slot 2 desktop](2026-12-24-SPECTRE-MPU-SD-DESKTOP.md). Tang Nano 20K,
72 MHz, slot 2 apps, the four `retained-test` scripts, 25 December 2026.
All 25 scene reports had zero scan misses.

## Clocks per instruction

The processor takes about 6.4 to 7.3 clocks for each instruction it retires,
whatever the work.

| Code | Clocks per instruction |
| --- | ---: |
| Painting (kernel C) | 6.1 to 6.7 |
| Graphics service overall | 6.2 to 7.1 |
| Shell and apps (FP-RISC) | 7.0 to 7.4 |
| App loading | 5.8 |

The processor's state list suggests at least 4 clocks for a register
instruction and about 6 for a load or store. That floor is read from the HDL
source and was not measured. How much of the rest is cache misses is not
known: the run had no miss counter. The 26 December run measures it:
4.00 clocks of every instruction are the state machine.

## One key event

Files End/Home key, three runs, 8 tiles repainted from a scene of 1,675
items. Input consumed to flip is 208 to 210 ms.

| Stage | Time |
| --- | ---: |
| Shell (Main) | 110 ms |
| Files | 21 to 25 ms |
| Storage actor | 4 ms |
| Graphics service: scene decoding and the rest | about 18 ms |
| Flatten the layers into one list | 6.0 ms |
| Bin the items into tiles | 9.5 ms |
| Compare each tile with the last scene | 9.2 ms |
| Build tile commands | 3.9 ms |
| Wait for the GPU | 1.6 ms |
| Wait for the flip | 22 to 26 ms |

* The shell runs about 1.09 million instructions for a key, over 11 turns.
* Painting work is about 30 ms here and about 63 ms when 57 tiles change.
  Flatten, bin and compare cost the same 25 ms whatever changed. Commands
  cost about 0.5 ms a tile and the GPU about 0.17 ms a tile.
* The flip wait is longer than one 16.8 ms scan, and 42 to 66 ms when a
  pointer repaint came just before, because the scene then waits for that
  flip too. Why a single flip takes more than one scan was not looked into.
* The test kernel also spends about 33 ms after each flip printing its
  observations. That is in the per-actor figures of the first run but not in
  the 208 to 210 ms, and a production `retained` kernel does not have it.
* A pointer-only move takes 20 to 38 ms.

Building the surface driver with `-O2` instead of `-Os` changed nothing:
flatten and compare stayed the same and binning rose from 9.5 to 11.5 ms.
These three walk about 110 KiB of scene memory through an 8 KiB cache, so
they are bound by memory, not by instruction count.

**Corrected on 26 December:** a run with miss counters shows these stages
wait for data at most 8 to 12% of the time, and binning spends a third of its
clocks in multiply or divide. See
[Where the processor's clocks go](2026-12-26-SPECTRE-MPU-WHERE-CLOCKS-GO.md).

## Inside the shell

Main is an app image on the card, so it carries no timers. A third run logs,
from the kernel, every scheduler switch and which layers Main re-sends with
how many entities. Main's time then follows from events that differ in one
thing.

| What Main did | Entities sent | Main |
| --- | ---: | ---: |
| Pointer move, nothing changes | 0 | 5.6 ms |
| Rebuild the Clock window layer | 54 | 60 ms |
| Rebuild the Files window layer, no key | 75 | 84 ms |
| Files End/Home key | 75 | 110 ms |
| Rebuild the overlay layer | 128 | 91 ms |
| Rebuild the overlay layer | 175, 193, 226 | 125, 140, 159 ms |
| Files layer and overlay | 300 | 232 ms |

So the 110 ms of a key is, in order:

| Part | Time |
| --- | ---: |
| Take the event, decide, ask Files | 1.9 ms |
| Take Files' reply, apply it, compare old and new state | about 20 ms |
| Rebuild and send the Files window layer | about 78 ms |
| The rest of the turn | about 6 ms |

* Main re-sends only the layer whose key changed. For a Files key that is
  the Files window alone: 75 entities, which the driver turns into 304
  items. The Clock, backdrop and overlay layers are not rebuilt.
* The cost follows the entity count with almost no fixed part: about 0.70 ms
  an entity for the overlay and about 1.1 ms for a window. That is 7,000 to
  10,000 instructions for each entity.
* Between Files' reply and the render call Main runs without blocking, so
  the kernel cannot split layout from building the entity list or copying
  it into the message. The next section does that with timers inside Main.
* While Main waits, a kernel relay actor takes 4.5 ms and Files 21 to 25 ms.
* An idle tick costs Main about 6.9 ms, 73 times in the 1.2 s between two
  clock repaints.

## Timers inside Main

A fourth run puts timers in Main itself. A copy of qos-guishell `725271c`
with [the timer patch](spectre-mpu/shell-timers.patch) reads `Sys.mtime`
(0.1 µs ticks) around each step and prints the differences. It was built
with Clock, Files and Terra II from the slot 2 sources and installed as
**card slot 3**: 5,184 sectors, CRC32 `68ff2e46`. Slots 0 to 2 are
unchanged, and slot 2 (`b2b8629e`) stays the desktop without timers. The
[log](spectre-mpu/stages-72-slot3-uart.txt) has every line; all 54 presentation
reports show zero scan misses.

One Files End or Home key, the same four events as above:

| Step in Main | Time |
| --- | ---: |
| Tidy and route, before Files is asked | 0.2 ms |
| Ask Files, wait, take the reply and apply it | 56.6 ms on the clock |
| of which Files runs 25.5 ms and the relay actor 4.5 ms | |
| which leaves Main | about 27 ms |
| Compare the visual key and the window content key | 0.3 ms |
| Build the window tree | 0.9 ms |
| Lay out and build the entity list (`S2.buildAtPos`, 73 entities) | 46.0 ms |
| Window buttons and tabs | 1.1 ms |
| Render call up to the flip, not timed directly | about 33 ms |

* **Layout is the largest single step: 46 ms, or 0.63 ms an entity.** Clock
  is the same rate (32.7 ms for 52). The overlay costs 0.39 ms an entity
  (87 ms for 225, 67.7 for 174, 47.2 for 128).
* Taking Files' reply costs Main about 27 ms, more than Files spends
  producing it.
* The render call cannot be timed from inside in a test kernel: it returns
  only after the kernel has printed its reports, about one second. The 33 ms
  is the kernel's count of Main's time (110 ms) less the steps above, so it
  is the cost of putting 75 entities into the message, by subtraction.
* A turn in which nothing changes spends 1.5 ms in the layer comparisons.
* Each printed line holds Main for 5 to 6 ms, since the UART write blocks.
  Lines printed inside a timed step are taken out of the figures above. With
  them the kernel counts 128 ms for Main in place of 110 ms, and a key takes
  223 to 237 ms to the flip in place of 208 to 210 ms.

The packages match slot 2 in size but not byte for byte:
main 1,107,153 bytes (`24612dec…`), clock 463,824 (`ce4dc194…`),
files 562,058 (`b7681e6d…`), terra 2,558,822 (`fbfa3c26…`). To use slot 3,
build the kernel with `HANDOFF_SLOT=3 DESKTOP_CRC32=68ff2e46`.

## A faster layout

[A change to the layout module](spectre-mpu/layout-faster.patch)
(`programs/mods/scene2d.fpr`, `fontm.fpr`) cuts the largest step. A profile
on the Mac showed 43% of the layout outside text going to attribute
lookups: each node's attribute list was scanned about 25 times, mostly to
find nothing. Text width was measured twice for each label, and a
character's advance was looked up through as many as 95 clauses in order.
The change scans a node's attributes once into a bit mask, measures a
label once, and finds an advance by binary search. The entity lists, slots
and sizes it produces are byte for byte the same on a tree that uses every
attribute kind.

It is installed with the timers as **card slot 5** (5,184 sectors, CRC32
`06617970`), and the same four scripts pass with zero scan misses in all
57 presentation reports ([log](spectre-mpu/stages-72-slot5-uart.txt)).

| Measured on the board | Slot 3 | Slot 5 |
| --- | ---: | ---: |
| Lay out the Files window, 73 entities | 46.0 ms | 20.0 ms |
| Lay out the Clock window, 52 entities | 32.7 ms | 13.8 ms |
| Overlay, 225 entities | 87.1 ms | 58.4 ms |
| Overlay, 128 entities | 47.2 ms | 32.0 ms |
| Main during a Files key, timers included | 128 ms | 102 ms |
| Files key to the flip, timers included | 223 to 237 ms | 194 to 207 ms |

* Both slots carry the timers, whose printing adds about 15 ms to a key.
  Without them a key was 208 to 210 ms on slot 2; a pack with the faster
  layout and no timers has not been built.
* The Mac count predicted 55% off for a window, and the board gives 57%.
  The overlay gains a third.
* **All four packages must come from one SDK build.** Changing the layout
  module changes the identity of the message types the shell and the apps
  exchange. Card slot 4 (CRC32 `22a69f8c`) holds a pack with the new Main
  and the earlier Clock, Files and Terra II: its desktop boots, and Clock
  stops on launch with "no matching pattern". Do not use slot 4.
  **Replaced on 26 December** by a pack built from main (CRC32 `43fc9590`):
  see [Where the processor's clocks go](2026-12-26-SPECTRE-MPU-WHERE-CLOCKS-GO.md).
* All six card slots are now written. Another pack needs a card whose slot
  area is erased, or a way to erase a slot.

Slot 5 packages: main 1,105,297 bytes, clock 463,832, files 558,777,
terra 2,558,822. To use it, build the kernel with
`HANDOFF_SLOT=5 DESKTOP_CRC32=06617970`.

## Launches

| Launch | Total | One kernel loader actor |
| --- | ---: | ---: |
| Clock | 4.71 s | 4.32 s (92%), 54 million instructions |
| Files | 6.02 s | 5.36 s (89%), 67 million instructions |

The split between reading the card and verifying the image inside that actor
was not measured.

## Idle load

With Clock open and no input, the processor is idle about 40% of the time.
Between two clock-tick repaints, about 1.2 s apart, the shell used about
500 ms and the graphics service about 230 ms. An input that arrives then
waits behind that work.

## Method

The kernel was built with temporary counters, kept as
[stage-counters.patch](spectre-mpu/stage-counters.patch) and not merged.
`FPR_SCHED_PROBE` makes the runtime call `fpr_sched_probe` at each dispatch
and return. The probe reads the cycle and retired-instruction CSRs and
charges the difference to the actor that was running; row 0 is the scheduler
loop. Painting (`Sys.mpuDraw` kinds 4, 5 and 15) is also counted on its own,
and in a second run each part of it.
An input event restarts the counters and each scene presentation prints
them. Printing is not charged.

The [first log](spectre-mpu/stages-72-uart.txt) has the per-actor rows only;
the [second](spectre-mpu/stages-72-parts-uart.txt) adds the `st part` rows and
the [third](spectre-mpu/stages-72-shell-uart.txt) the `st run` and `st layer`
rows. A `st run` of about 217 instructions is the actor yielding after its
fuel ran out, not a stage of its own.
In both, `role` 3 marks the
graphics service (it draws and reads input), pid 1 is Main, pid 2 Clock and
pid 3 Files. Divide clocks by 72,000 for milliseconds. `entities` in the first log is always 0:
that counter was never wired.

```sh
git apply docs/spectre-mpu/stage-counters.patch
export HANDOFF_SLOT=2 DESKTOP_CRC32=b2b8629e QOS_PROCESS_HANDLES=1 SPECTRE_MHZ=72 MPU_STAGES=1
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT" retained-test
```

Load and replay as in the slot 2 record. The fabric was HDL's 72 MHz build
with the three processor timing cuts of 25 December, which do not change how
many clocks an instruction takes.
