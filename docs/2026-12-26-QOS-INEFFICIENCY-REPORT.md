# QOS inefficiency review - 2026-12-26

Kind: review, 26 December 2026. No QOS code was changed.

This page records the inefficiency review of QOS that was delivered to Jack
in chat on 26 December 2026. It writes that review down. It does not redo
the review, and it does not propose code changes.

## Revision

The source was reviewed at QOS `origin/main`
`0d29105c821f99cb89dbc23b8d48f396e95833ae`, committed 26 December 2026 at
10:15 AM AEDT ("SRS models of the namespace, recovery copies and the
storage log"). The GUI shell submodule `external/qos-guishell` is pinned at
`a6ffd12`. QOS pins FP-RISC `d8fd5d31` (`fprisc.lock.json`).

The Main profile of that commit did not build on the review machine: the
compiler was killed for running out of memory on three attempts, reaching
about 3.9 GB resident. Runtime numbers are therefore from the earlier main
build `f00f6ae76cabc61f354389a39c4d0082da5f8d64` (25 December 2026,
4:38 PM AEDT).

Between `f00f6ae` and `0d29105c`:

- `programs/mods/graphics.fpr`, `programs/mods/glsvc.fpr` and `hal/unix`
  are unchanged.
- The GUI shell submodule changed only from `725271c` to `a6ffd12`,
  "Repin std/fs to v19.0".
- `programs/mods/qlog.fpr` changed only storage-related pins.
- `programs/mods/scene2d.fpr` did change, but only the layout of frames
  that are actually drawn.

## Method

- **Read** the source at `0d29105c`, including the GUI shell submodule at
  `a6ffd12`.
- **Measured** idle polling, idle CPU and resident memory on the earlier
  main build `f00f6ae`. The Main profile of `0d29105c` did not build, so
  that commit was not run.
- **Took** Spectre MPU frame cost, app launch time and board idle cost from
  the 25 December record
  [Where a Spectre-MPU desktop event spends its time](2026-12-25-SPECTRE-MPU-STAGE-TIMES.md).
  Those figures were not remeasured.
- **Took** the 25 December desktop idle CPU, idle redraw and resident
  memory figures from
  [QOS and GUI Shell desktop performance](2026-12-25-GUI-PERFORMANCE-REPORT.md).
  Those figures still hold for `f00f6ae`.

Where a number came from an earlier record rather than a new measurement,
this page says so. Where something was inferred from reading code and not
measured, this page says so.

## Answer

Yes, QOS does some inefficient work. Ranked:

1. The desktop keeps polling input about 60 times a second while idle, even
   though it does not redraw.
2. On the Spectre MPU, drawing a changed frame is expensive: layout,
   flattening, binning and comparing tiles, and copying the scene into the
   message. From the 25 December stage-time record, not a new measurement.
3. On the Spectre MPU, launching an app takes seconds, mostly in one kernel
   loader actor. Also from that record.
4. Smaller items, inferred from reading the code and not measured: storage
   lookups scan the whole index, and a few host threads wake on fixed
   timers.

## 1. Idle polling loop

Confirmed by the code, and measured on `f00f6ae`.

`external/qos-guishell/src/guishell.fpr`, in `runSized` (around line 857),
sets:

```
cfg = {env = (q, tiles, mt, jobs, sessions), mt = mt, tick = 166667, input = Some inp, render = frames};
```

166667 is 16.7 ms on the 10 MHz clock, about 60 turns a second.
`std/gameframe.fpr` (pinned FP-RISC) runs the loop: `collectEventsUntil`
calls `drainUntil`, which asks the input actor to Poll. The shell's input
actor (`guishell.fpr`, `inputStep`) then calls the graphics service.
`programs/mods/graphics.fpr` poll calls `be.poll`, and
`hal/unix/gfx.c` `gfx_input_poll_raw` calls `glfwPollEvents`. The shell
also drains its message port every turn. If nothing visible changed, the
retained frame skips drawing but still waits out the tick. A separate
`STick 100` delivers a tick event every 100 ms.

Measured: under gdb, `gfx_input_poll` ran 576 times in about 10.02 s of
idle, about 57 times a second. gdb slows the process, so treat that rate as
approximate. The window was from `gdb.start` 1798279435.387406506 to
`gdb.end` 1798279445.409125409. A profiled idle run logged only the
startup frame or frames, so the polling does not redraw.

Idle CPU of one core: 0.75%, 1.10% and 1.40% over three 20 s windows, and
0.73% in a 15 s profiled run. Resident memory about 165 MiB, of which about
93 MiB was anonymous.

On the Spectre MPU it costs much more. From
[the 25 December stage-time record](2026-12-25-SPECTRE-MPU-STAGE-TIMES.md),
not a new measurement: an idle tick costs Main about 6.9 ms, 73 times in
the 1.2 s between two clock repaints. With Clock open and no input, the
processor was idle only about 40% of the time.

It is intentional.
[Main idle CPU](2026-10-15-GUI-IDLE-CPU.md) says the retained driver
"still collects input, event ports and ticks at the configured cadence".

## 2. Spectre MPU frame cost

From the 25 December stage-time record, not remeasured. The Spectre MPU
board was not checked in this review.

A Files End/Home key took 208 to 210 ms to reach the flip, and Main spent
about 110 ms of that.

Layout was Main's largest step. The faster `scene2d` layout, commit
`40f204f` on current main, cut the Files window layout from 46.0 ms to
20.0 ms on card slot 5. Both slot measurements included timers that print.

Flattening, binning and comparing tiles cost about 25 ms whatever changed.

Putting the 75 entities into the render message was estimated at about
33 ms by subtraction. The stage-time doc says: "The 33 ms is the kernel's
count of Main's time (110 ms) less the steps above, so it is the cost of
putting 75 entities into the message, by subtraction." A separate note
says the test kernel spends about 33 ms after each flip printing
observations, which is not in the 208 to 210 ms. Those two 33 ms figures
are different costs.

Taking Files' reply cost Main about 27 ms.

## 3. Spectre MPU app launch

From the same 25 December record, not remeasured.

Clock launched in 4.71 s, and Files in 6.02 s. One kernel loader actor
took 4.32 s (92%) and 5.36 s (89%). The split between reading the card and
verifying the image was not measured.

## 4. Storage index scan

Suspected from the code, not measured.

In `programs/mods/qlog.fpr`, `idxLatestE` walks the whole in-memory index
and compares each entry's url (`ilGoE`, around line 1500), and replay
walks it too. The source notes that per-url indexes would be the next
step. Each read also reads the superblock page once, which the comments
describe as a device liveness check, so that read is intentional.

## 5. Host timer wakeups

Cheap on Linux.

The shutdown watcher in `qos/portable/host.c` polls every 10 ms. One
thread showed about 99 voluntary context switches a second while idle.

`qos/portable/park.c` caps a hart wait at 20 ms, so a missed wake cannot
strand a worker. Two threads showed about 50 switches a second, which
matches that cap.

Those threads each used about 0.05% of one core.

## What looked fine

- The idle desktop does not redraw.
- App sessions and app workers park on the mailbox with `Sys.waitInbox`
  and use a 16 ms sleep only as a fallback (`programs/mods/appsession.fpr`,
  `programs/mods/appjobs.fpr`).
- The disk worker waits on a condition variable.
- Portable deadline waits park rather than poll.
- The 2 µs block spin in `qos/appside/hal.c` is intentional, to avoid a
  kernel sleep on short cross-hart replies.
- The storage index avoids re-reading the disk for cached records.
- The SHA-256 checks when loading an image, and the extra reads and copies
  in `SaveFile`, are integrity and durability work.
- The optional renderer retention flag `FPR_GFX_RETAIN_UI` is off by
  default, but the MVU retained driver already skips unchanged renders.
- The 25 December desktop figures still hold for `f00f6ae`: idle CPU
  around 1%, no idle redraw, and about 165 MiB resident. Those figures
  are from
  [QOS and GUI Shell desktop performance](2026-12-25-GUI-PERFORMANCE-REPORT.md),
  not a new measurement of `0d29105c`.

## Not checked

- A build or run of `0d29105c` itself.
- The Spectre MPU board, so findings 2 and 3 and the board idle cost come
  from the 25 December record.
- The desktop with apps installed, and app launch time on Linux.
- Storage cost against log size, the network path under load, native
  RISC-V and other hosts, and a physical display.
- A function-level profile: `perf` and `strace` were not installed, and
  gdb was used only to count calls.

Nothing in QOS code was changed by the review.
