# riscv32-qos and riscv64-qos as ordinary targets

Kind: how it works. Follows the [RV32 target proposal](2026-12-21-RISCV32-QOS-PROPOSAL.md)
and covers its first milestone for both word sizes. An installed SDK and
QEMU are enough to build an app and run it:

```sh
qos new tally --kind app && cd tally
qos build --target riscv32-qos
qos run --target riscv32-qos
```

`riscv64-qos` works the same way. The project does not change, and
`qos build && qos run` still gives the Portable app on an AArch64 host.

## What each command does

* `qos build --target T` writes `build/T/BOARD/ID.qa`. The board defaults to
  the QEMU machine. `--board tangnano20k` also checks the board's memory
  limit and is RV32 only. A desktop app takes `--window foreground` (the
  default), `hosted` or `paged`. This replaces `QOS_RV32_WINDOWED`.
* `qos run --target T` boots the SDK's own kernel on QEMU with the app on
  its disk, `data/ID-riscv32.disk` or `data/ID-riscv64.disk`. What the app
  saves stays there. The command exits 0 after the app's answer and 1 if the
  app fails or its archive is refused.

The kernel is [apprunner.fpr](../programs/apprunner.fpr). It provides the
Files, Clock (`/services/clock`), and on-demand Timer (`/services/timer`)
services at the URLs the manifest asks for. An app that asks for anything
else is told so before it starts.

## One contract for images and kernels

Every native kernel and image is now compiled with `FPR_PROCESS_HANDLES`,
actor plane ABI 9. `QOS_PROCESS_HANDLES` is gone. Before, the option decided
the ABI, worked only on one RV32 hart, and had to match on both sides.

A one-hart kernel recycles the records of ended processes, so it names
actors by number and an old name cannot reach a new actor. A kernel with
more harts keeps every record and names actors by address. The kernel tells
each image which it does, so one image runs under both.

## What the SDK carries

`tools/stage-portable-sdk.sol --riscv-bin DIR` takes the GNU
`riscv64-unknown-elf-` tools and adds `riscv/`: one assembler and linker,
and for each word size the process runtime, libgcc, link script, ABI record
and QEMU kernel. `qos` checks their digests before each build and run.
Without the option the SDK has no RISC-V targets and the stager says so.

These are GNU binutils. Settle their licence notices and source offer before
putting them in a public release.

## Checks

CI stages the SDK, runs `tools/sdk-counter-check.sol` on both targets,
scaffolds and runs a new app, and builds Clock and Files for both. The
counter is killed after it saves, must recover the value on its second run,
and must be refused a write outside its grant.

## Not covered yet

* `qos run --board`: a physical board still needs its own kernel, pack and
  loader. See the [Spectre-MPU guide](../bsp/spectre-mpu/README.md).
* Graphics, input, and network services in the QEMU kernel. Desktop apps
  build for both targets and run on QEMU only inside a test kernel.
* Run disks (`data/ID-riscv32.disk`, `data/ID-riscv64.disk`) now compact
  automatically when the 128 MiB DATA partition fills, preserving all saved
  app records while reclaiming superseded app archives.
