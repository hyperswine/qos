# Where the Spectre-MPU processor's clocks go

Kind: measurement. Follows
[Where a Spectre-MPU desktop event spends its time](2026-12-25-SPECTRE-MPU-STAGE-TIMES.md),
which found 6.4 to 7.3 clocks an instruction and could not say how much of
that was cache misses. Tang Nano 20K, 72 MHz, slot 2 apps, the four
`retained-test` scripts, 26 December 2026. All 20 scene reports had zero
scan misses.

## Result

**The processor's state machine is the cost, not memory.** Every instruction
spends exactly 4.00 clocks in decode, operand, execute and retire, whatever
the code. Waiting for a cache miss is at most 11% of all clocks.

| Code | Clocks an instruction | State machine | Fetch | Data access | Multiply, divide |
| --- | ---: | ---: | ---: | ---: | ---: |
| Everything, 17.6 s | 6.38 | 4.00 | 1.29 | 0.86 | 0.04 |
| Kernel actors other than graphics | 5.90 | 4.00 | 1.20 | 0.69 | 0.00 |
| Graphics service | 6.54 | 4.00 | 1.17 | 1.19 | 0.18 |
| Shell (Main) | 7.18 | 4.00 | 1.98 | 1.19 | 0.02 |
| Files | 7.12 | 4.00 | 1.78 | 1.33 | 0.01 |
| Clock | 7.52 | 4.00 | 2.08 | 1.41 | 0.03 |

"Everything" also holds 0.19 clocks an instruction asleep (3% of clocks, all
in the scheduler loop).

A fetch needs one clock when it hits and two when the instruction spans two
words. What is left is waiting:

| Code | Fetch wait | Data wait, at most | Fetch misses per 1,000 instructions | Data read misses per 1,000 | Split fetches |
| --- | ---: | ---: | ---: | ---: | ---: |
| Everything | 4.1% of clocks | 7.1% | 11.1 | 6.6 | 2.3% of instructions |
| Graphics service | 2.6% | 9.9% | 5.3 | 9.7 | 0.0% |
| Shell (Main) | 11.9% | 9.5% | 33.8 | 18.6 | 12.4% |
| Files | 9.8% | 11.1% | 27.7 | 17.6 | 8.4% |
| Clock | 13.3% | 11.2% | 43.8 | 24.2 | 8.0% |

* A fetch miss costs 23 to 25 clocks in app code.
* "Data wait" is the clocks in a data access beyond two for each access. It
  is an upper bound: the shortest accesses measured take 3.0 clocks (the
  flip wait, which only polls device registers), so part of it is not
  waiting for memory.
* App code (FP-RISC, compressed instructions) misses three to eight times as
  often as kernel C and has split fetches the kernel does not. That is the
  whole difference between 5.9 and 7.2 to 7.5 clocks an instruction.

## Painting

| Stage | Clocks an instruction | State machine | Fetch | Data | Multiply, divide | Data wait, at most |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Flatten | 6.42 | 4.00 | 1.14 | 1.28 | 0.00 | 12.3% |
| Bin | 9.27 | 4.00 | 1.12 | 1.13 | 3.02 | 8.1% |
| Compare | 7.24 | 4.00 | 1.37 | 1.83 | 0.05 | 10.9% |
| Build tile commands | 6.67 | 3.97 | 1.11 | 1.39 | 0.19 | 11.8% |

* **The earlier page was wrong to call flatten, bin and compare bound by
  memory.** They wait for data at most 8 to 12% of the time.
* **Binning spends a third of its clocks in multiply or divide**, 3.0 clocks
  for each instruction it runs. That is the one stage where something other
  than the state machine is large, and it is in the code, not the cache.
* Compare makes a data access every second instruction.

## What it means for the processor

Removing every cache miss would take the desktop from 6.4 to about 5.7
clocks an instruction. The four fixed clocks are 63% of all clocks, so that
is where a large gain can come from. This is the case the HDL pipeline
proposal makes, and these figures support it. How many clocks a pipeline
would need for this workload is not measured here: that depends on branches
and on loads followed by their use, which these counters do not count.

## Method

The fabric is HDL's 72 MHz build with `SPECTRE_PERF=1` (`perf-72`, seed 3):
eight counters read as `hpmcounter3` to `hpmcounter10` (HDL
`components/improved-rv32imac/perf.fpr`). The board diagnostic passed three
times on it before this run.

[stage-counters.patch](spectre-mpu/stage-counters.patch) now reads them when
built with `MPU_PERF=1` and charges them as it charges clocks and
instructions: to the running actor and to each painting stage. Each report
gains `st where` lines. [The log](spectre-mpu/where-72-uart.txt) has all 20
reports and [where.py](spectre-mpu/where.py) adds them up:

```sh
python3 docs/spectre-mpu/where.py docs/spectre-mpu/where-72-uart.txt
```

State machine clocks are the clocks less fetch, data, multiply/divide and
sleep clocks. Fetch wait is fetch clocks less one for each instruction and
one more for each split fetch.

```sh
git apply docs/spectre-mpu/stage-counters.patch
export HANDOFF_SLOT=2 DESKTOP_CRC32=b2b8629e QOS_PROCESS_HANDLES=1 SPECTRE_MHZ=72 MPU_STAGES=1 MPU_PERF=1
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT" retained-test
```

A kernel built with `MPU_PERF=1` traps on a fabric without the counters.

## The kernel had to come from an older commit

The run used QOS `22ee7447` with the patch, and FP-RISC `d6419f04`. A
`retained-test` kernel from main (`cfe45e57`) does not bring up the desktop
on this card, with or without the patch and on the qualified fabric too.
Two separate causes, found by booting plain kernels on the board:

| Kernel | Compiler | Result with slot 2 |
| --- | --- | --- |
| `22ee7447` | `d6419f04` | desktop comes up |
| `c08c8427` | `d6419f04` | Main stops with `HUD refused -1` |
| `c08c8427`, `bsp/spectre-mpu/hud.fpr` from `22ee7447` | `d6419f04` | `HUD refused -1` |
| `c08c8427`, `programs/mods/fontm.fpr` from `22ee7447` | `d6419f04` | desktop comes up |
| `22ee7447` | `d8fd5d31` (the lock) | nothing after `desktop storage ready` for 160 s |

1. **`c08c8427` gave `fontm.fpr` two signatures** (`width`, `wGo`). The
   scene module uses it, so the identity of the scene's types changed. The
   kernel's graphics service and the shell share those types in the render
   message; a kernel from after the change does not recognise the entities a
   shell from before it sends, `submit` in `hud.fpr` falls to its last case,
   and the service answers -1. Nothing is wrong with either side alone:
   **the app pack on the card and the kernel must be built from the same
   `scene2d.fpr` and `fontm.fpr`.** The failure names neither.
2. **The locked compiler is older than the one the packs were built with.**
   `fprisc.lock.json` names `d8fd5d31`; the slot 2 pack and every board run
   since 24 December used a checkout at `d6419f04` or later. Between the two
   the runtime gained entry points for building a message in place
   (`fpr_msg_con` and two more). That an app from the newer compiler calls
   one the older kernel does not have is the likely reason for the silence;
   it was not proven.

Slot 5 also stops with `HUD refused -1` under a kernel from main. Its
sources are not recorded exactly (the layout patch was applied to a working
tree), so which module differs was not found.

## Branches and jumps (27 December)

The processor build gained four more counters: conditional branches,
taken ones, direct jumps and indirect jumps, each counted as it retires.
The patch reads them with the others (`branch= taken= jump= indirect=`).
Same four scripts, kernel from `cfe45e57` on slot 4, counter fabric at
72 MHz: 21 reports, zero scan misses
([log](spectre-mpu/where-72-branches-uart.txt)).

| Code | Clocks an instruction | Branches per 1,000 | Taken | Direct jumps per 1,000 | Indirect jumps per 1,000 | Redirects per 1,000 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Main | 7.09 | 172 | 42% | 48 | 56 | 176 |
| Files | 7.01 | 165 | 45% | 38 | 70 | 183 |
| Clock | 7.39 | 159 | 46% | 36 | 66 | 175 |
| Graphics service | 6.56 | 236 | 53% | 27 | 30 | 182 |
| Paint: flatten | 6.42 | 127 | 97% | 117 | 3 | 243 |
| Paint: bin | 9.26 | 165 | 50% | 60 | 0 | 143 |
| Paint: compare | 7.24 | 261 | 10% | 24 | 0 | 49 |
| Paint: emit | 6.62 | 215 | 78% | 13 | 2 | 181 |

A redirect is a taken branch or any jump. Apps redirect about 180 times
per 1,000 instructions, and indirect jumps (returns and calls through a
register) are as large a part of that as taken branches. The other
columns agree with the first run: the state machine is 4.00 clocks in
every row, apps miss on 25 to 39 fetches per 1,000 instructions.

The totals of this run are not comparable with the first: 61 of its 67.5
seconds are the scheduler and kernel actors idling between scripts.

Two things about the method changed:

* The patch now raises the console backlog of the stage kernel from 4 KiB
  to 64 KiB (`hal/link/qlink_port.h`, under `MPU_STAGES`). The reports
  are several KiB each and are printed whether or not a host is
  listening. With 4 KiB the port dropped output and a script then timed
  out waiting for its line: three runs failed that way before the cause
  was found, including one of the first run's kernel, which had passed
  the day before.
* After a drop, the board sometimes sent nothing more to the host for the
  rest of the script. That looks like a fault in the port's replay after
  an overflow. It was not looked into.

## What a fill waits for, and reads against writes (27 December)

The processor build gained four more counters
([hdl board README](https://github.com/hyperswine/hdl/blob/main/boards/tangnano20k/spectre-mpu/README.md)):
clocks a fetch's cache fill waited for SDRAM to accept it, the same for a
data read's fill, clocks in data accesses that write, and instructions that
wrote memory. [stage-counters.patch](spectre-mpu/stage-counters.patch) now
reads all sixteen and [where.py](spectre-mpu/where.py) prints them. One run
of the four scripts on the sixteen-counter build at 72 MHz, card slot 4, no
scan misses ([log](spectre-mpu/where-72-waits-uart.txt)):

| | Main | Files | Clock | Graphics service |
| --- | ---: | ---: | ---: | ---: |
| Clocks an instruction | 7.10 | 7.02 | 7.41 | 6.54 |
| Fetch fills per 1,000 instructions | 30.0 | 24.9 | 38.9 | 6.8 |
| Clocks a fetch fill waited for SDRAM | 7.5 | 7.1 | 6.4 | 7.3 |
| Data fills per 1,000 instructions | 18.6 | 15.2 | 20.5 | 9.3 |
| Clocks a data fill waited for SDRAM | 9.0 | 9.9 | 9.7 | 10.6 |
| Share of data accesses that write | 39% | 40% | 41% | 28% |
| Clocks a write | 5.90 | 6.41 | 6.11 | 7.18 |
| Clocks a read | 4.08 | 3.66 | 4.21 | 3.23 |

* A fill waits 6 to 11 clocks before SDRAM takes it; an idle SDRAM takes it
  in one. That is 0.22 clocks an instruction for Main's fetches and 0.17 for
  its data reads, 5.5% of its clocks together. The counters do not say what
  SDRAM was busy with (a scanout row, a graphics engine, a store, a refresh).
* A fetch fill costs Main 25.7 clocks in all. About 8 of the remaining 18
  are the burst up to the wanted word; the rest is fetches held until a
  burst ends, because the cache answers nothing while one is in flight. That
  split is read from the hardware description, not counted.
* A write takes about 6 clocks against a minimum of two, a read about 4.
  Writes wait for the one-entry store buffer: 0.38 clocks an instruction in
  Main, 5.4% of its clocks.

The patch also raises the qlink console backlog to 64 KiB under
`MPU_STAGES`. With sixteen counters a report is longer, and at 4 KiB the
port dropped output and the replay timed out waiting for the desktop.

## A cache that answers during a fill, and processors that fetch ahead (27 December)

Two hardware changes in the hdl repository were measured with this page's
kernel (sixteen counters), card slot 4 and the same four scripts at 72 MHz.
Every run made 21 or 22 reports with no missed frame. The hdl page
`docs/2026-12-26-SPECTRE-MPU-PIPELINE-PROPOSAL.md` has the method and the
limits.

| Hardware | Runs | Files, ms | Files | Main | Clock | Everything |
|---|---:|---:|---:|---:|---:|---:|
| Multicycle core, cache as before | 3 | 187.5 | 7.02 | 7.10 | 7.40 | 5.98 |
| Multicycle core, cache answers words as they arrive | 2 | 182.3 | 6.82 | 6.85 | 7.09 | 5.94 |
| `pipe`: fetch queue | 1 | 140.7 | 5.26 | 5.21 | 5.55 | 4.47 |
| `pipe2`: and a decode slot | 2 | 123.5 | 4.62 | 4.58 | 4.90 | 4.22 |
| `pipe3`: and a guess for JAL and branches | 3 placements | 121.1 | 4.53 | 4.43 | 4.81 | 3.86 |

The last four columns are clocks an instruction. Files runs the same 1.92
million instructions each time, so its milliseconds compare directly: the
last row does that work in two thirds of the time.

In the three `pipe` rows two counters mean something else, and `where.py`
still prints them under the old names: "fetch" is clocks with nothing to
run because the fetch unit had not delivered, and "split" is the number of
times the fetch unit was emptied. With the guess, Main empties it 102 times
per 1,000 instructions instead of 182, and the kernel 25 instead of 208.

`docs/spectre-mpu/where-72-pipes-uart.txt` holds the summary rows of one
run of each (`s1` streaming cache, `p1a`, `p2a`, `p3a`).

None of the three is the default processor: they pass on the board, and
they do not close 72 MHz at Gowin's slow corner on every placement.

## Card slot 4 now matches main

Done the same day. Slot 4 held the pack marked "do not use" (CRC32
`22a69f8c`). It now holds a pack built from QOS `cfe45e57` with FP-RISC
`d6419f04`: **5,237 sectors, CRC32 `43fc9590`**. `fprisc.lock.json` moved
from `d8fd5d31` to `d6419f04`, the compiler every board run since
24 December has used.

| Package | Source | Bytes | SHA-256 starts |
| --- | --- | ---: | --- |
| Main | qos-guishell `0f9b5fb`, `spectre/handoff` | 1,111,033 | `8c58d3458353…` |
| Clock | qos-clock `267f388`, paged, `tests/mpupages/clockpage.fpr` | 465,276 | `42d16157895a…` |
| Files | qos-files `eb46414`, paged, `tests/mpupages/filespage.fpr` | 582,841 | `f43debd48ecc…` |
| Terra II | terra-ii `3325cad`, Classic, ten model banks | 2,558,614 | `d5588bca5c54…` |

This Main has no timers, unlike slots 3 and 5.

Checked on the board, 72 MHz, qualified fabric (`cut5-72`), kernels from
`cfe45e57`:

* `retained-test`, four scripts: 25 scene reports, zero scan misses
  ([log](spectre-mpu/slot4-main-retained-uart.txt)).
* `handoff-test`, five scripts: 35 reports, zero scan misses, final masks
  `live=127 geometry=63` ([log](spectre-mpu/slot4-main-handoff-uart.txt)).
* A read-only audit before and after: slot 4 checks to the new CRC with its
  five entries; slots 2 and 5 still check to `b2b8629e` and `06617970`.
* `tools/sweep.sol` passes with the new lock.

```sh
export HANDOFF_SLOT=4 DESKTOP_CRC32=43fc9590 QOS_PROCESS_HANDLES=1 SPECTRE_MHZ=72
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT" retained-test
```

The stock installer writes only erased sectors, so the pack went in with a
one-off stage, [replace-slot.c](spectre-mpu/replace-slot.c). It refuses
unless the slot's marker names the pack to replace, erases the marker first,
writes and reads back each sector, erases the rest of the slot and writes
the new marker last. `write.h` limits it to the slot's own marker and
sectors. It is a record, not part of any build.

The pack recipe is the one of the slot 2 page: `qos/qosp` and
`tools/stage-portable-sdk.sol` from a full checkout (with
`external/qos-guishell` and `.fpr/deps` present), `qos build --target
riscv32-qos --board tangnano20k --window foreground|paged` for each package,
then `tools/mkdisk.sol` and `tools/pack-handoff.c`.

Not done: the `terra-preview` script, a run at 54 or 81 MHz, and any change
to which slot the default build names. The CI workflows read the lock, so
they will now build with `d6419f04`; no CI run has checked that yet.

## Limits

* One run of each script on one placement. The counts are exact, so the
  figures move only with what the scripts happen to do.
* Stores that wait for the one-entry buffer show as data clocks, not as
  misses. Reads of uncached memory show only as clocks.
* The test kernel's printing is inside "Everything" (the `testprint` stage,
  1.05 s) but is not charged to an input event.
