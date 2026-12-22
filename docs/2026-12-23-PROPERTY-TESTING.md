# Replaying QOS property tests

23 December 2026

The property suites exercise production code with generated inputs. Start with
the host suite for a fast check without a disk or scheduler. Use Portable to
check the real actor protocols and storage owner. The allocator test also
boots a small, diskless executable on each RISC-V width.

## Running the suites

Run from the QOS root with a built FP-RISC checkout. Set `FPRISC_ROOT` if the
checkout is elsewhere. For Portable, set `SDK` to the prefix of a development
SDK staged from this tree with the headless host. The [developer workflow](2026-12-23-DEVELOPER-WORKFLOW.md)
explains staging. The Terminal argument points to the extracted app checkout.

```sh
export FPRISC_ROOT="$(cd ../fprisc && pwd)"
export FPR_HOME="$PWD"
export FPR_PATH="$PWD/programs:$FPRISC_ROOT"
"$FPRISC_ROOT/fpr" sol tools/property-check.sol host
"$FPRISC_ROOT/fpr" sol tools/property-check.sol system "$SDK"
"$FPRISC_ROOT/fpr" sol tools/property-check.sol terminal "$SDK" ../qos-terminal
"$FPRISC_ROOT/fpr" sol tools/allocator-properties.sol
```

The first three commands take an optional `--seed N --cases N` pair. All
start at 1984 by default. Counts apply to each generated property, with
1,000 cases on the host, 32 for the system and 128 for Terminal. Portable
uses `qos test` in temporary project copies. The SDK creates and removes its
own scratch disk. The tested storage stack can only reach the in-memory
block actor. The standalone system project also runs directly under
headless qosp without a disk.

The allocator command needs a C compiler, `riscv64-unknown-elf-gcc` with
RV32 and RV64 support, and both QEMU system emulators. Use `--host` for
a host-only check or `--mac` on Apple Silicon with Rosetta to include both
Mac architectures. For a custom host and RISC-V trace, pass
`--seed 739 --steps 513`. A missing requested tool fails the run.

## What each stage checks

| Stage | Production code and oracle |
| --- | --- |
| 1. Desktop | [Editor](../tests/editbufproperties.fpr) compares text and cursor coordinates against a character list after each edit and separately checks UTF-8 boundaries. [Terminal](../tests/sdk-apps/terminal.fpr) compares the pending prompt with a plain string through typing, deletion, stale replies, resizing, focus and history. [Geometry](../tests/properties/desktop.fpr) checks tile corners, page ownership, scrollbar bounds, monotone clicks and lossless wrapping of unbroken text. |
| 2. Commands and sessions | [Command traces](../tests/properties/commands.fpr) compare dispatch, cancellation, debounce and completion with an absolute-tick model. [Resource sessions](../tests/sdk-system/actors.fpr) use a real router and sensor provider. They check one resolution, narrowed reads and writes, duplicate independence, revocation and zero live sessions after close. |
| 3. Permissions and configuration | [Policy checks](../tests/properties/policy.fpr) cover desktop job modes, sibling path collisions, exclusions, malformed paths, listing visibility, file limits, stale revisions and RAM budgets. |
| 4. Storage | [Files, BlockDB and QLog](../tests/sdk-system/storage.fpr) check owner restart, replace and delete, a torn inactive slot followed by retry, and two independent record histories through appends, tombstones, replacements and packed records. Restart checks the logical head, log verification, latest values, counts and replay. A second compaction must preserve the compacted head and live data. |
| 5. Actors | [Two producers](../tests/sdk-system/actors.fpr) send distinct sequences to one mailbox. A generated receive order checks FIFO per sender without imposing a global order. One sender exits normally and the other is stopped. Both must terminate and reject further sends. |
| 6. Runtime | [The C harness](../tests/host/allocator_properties.c) links the selected FP-RISC runtime's buddy allocator. It checks live bytes after every operation, including failed growth, capacity, alignment, disjoint extents, free accounting and final coalescing across two unequal roots. The QOS block hash folds relative offsets and capacities into a portable digest. |

## Reproduction and failure handling

[The generator](../sdk/qos/property.fpr) advances a Park–Miller seed once
per case. Use `values seed field count bound` with a separate field number
per stream. Consecutive cases then avoid reusing the previous trace shifted
by one event. The original `qos/test.draw` API retains its original sequence.

A failed property reports the specific seed. Pass it to the same suite with
`--cases 1`. For example, the first host case reproduced the wrapping defect.

```sh
"$FPRISC_ROOT/fpr" sol tools/property-check.sol host --seed 1984 --cases 1
"$FPRISC_ROOT/fpr" sol tools/property-check.sol system "$SDK" --seed 6 --cases 1
```

The runner saves failures in `build/properties/<suite>-<seed>-<cases>.log`.
CI retains these logs on failure. `traces` repeatedly removes individual
events. `intTraces` also tries zero and halving nonnegative operands, then
retries deletion. Each predicate must rebuild its initial state. The result
is locally reduced. The actor and storage tests report the failing seed
without shrinking live schedules. The allocator prints its seed and first
failing step in hexadecimal. Replay the same seed and step count in decimal,
or shorten the prefix to the failing step for an operation failure.

The [block fixture](../tests/sdk-system/pages.fpr) saves an immutable
page image at the selected flush. The test restores that image before
running normal recovery. For append, a flush of DATA alone must leave the
old head authoritative. Compaction cuts 1 through 6 cover staging, both
PREPARED seals, the DATA copy and both stable seals. Cut 1 keeps the old
head. Cuts 2 through 6 must return the compacted head. To select a cut use
`1 + seed % 6`. Seeds 6, 1, 2, 3, 4 and 5 cover them in order.

## Evidence and limits

Local checks used the QOS tree based on `5c584a1`, the development compiler
checkout `3917a237` and Terminal `396d44c`. CI uses the compiler revision
in `fprisc.lock.json` and pins the Terminal fixture separately.

* The M1 ran all 12 host checks, including 10 generated properties, with
  10,000 cases each from 1984 and 1,000 each from 2147483646. The separate
  Terminal run passed 1,000 cases per property.
* The M1 passed three runs of the five Portable properties with the same
  32 cases each. Each run covered all six compaction cuts. The M4 also
  exercised single-case SDK execution and the failure reporting path.
* The real wrapping failure reduced to `[0, 0]`, a single `é` in a one-pixel
  pane. The [regression](../tests/scrolltext.fpr) also checks three- and
  four-byte characters. In a throwaway Terminal copy, disabling Backspace
  yielded `[0, 2]` (type `a`, Backspace). The unmodified app passed.
* The 2,048-step allocator trace from seed 1984 produced `101c46ab` on
  ARM64, x86-64 under Rosetta, RV32 and RV64 under QEMU. Seed 739 produced
  `27101e4e` over 513 steps on ARM64 and both QEMU targets.

These are local results. The suite samples legal inputs, failures and
scheduler interleavings. It cannot prove race freedom, exhaust every UTF-8
grapheme or reproduce an arbitrary physical storage failure. Flush snapshots
exercise ordered persistence. The torn-write case uses BlockDB's corruption
fixture. The cross-target harness uses one hart and a 64-byte minimum block
to force fragmentation in 12 KiB. It does not boot the full OS or measure
hardware performance.
