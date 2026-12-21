# A QOS Native target for ExtBase applications on RV32

21 December 2026 · Design proposal and roadmap · QOS `e371fcb`

An application author should be able to take an ordinary FP-RISC ExtBase
project, select `riscv32-qos`, build it with the installed SDK and install
the resulting `.qa` on a Tang Nano 20K. Changing the application should
require neither a new kernel nor a new FPGA bitstream. The first proof
is a small application that saves and restores a value. The end-to-end
test is launching Terra II from the QOS GUI shell on HDMI.

This extends the [proposed message ABI](2026-10-11-BUILTIN-KERNEL.md#the-message-abi-riscv32-qos-riscv64-qos),
the [device classes](2026-11-18-DEVICE-CLASSES.md) and the
[direction for standalone SDK apps](2026-12-18-REAL-APPS.md).
The milestones and command syntax below are proposals. The existing
hardware measurements cover separate systems.

## What the developer should see

Keep one project and one application entry point. For example, in the
same checkout of a project whose default target is Portable, the proposed
cross-build would be

```sh
qos build --target riscv32-qos --board tangnano20k
qos disk add test.disk build/riscv32-qos/tangnano20k/terra-ii.qa
```

The proposed target selects the RV32 Native calling convention, word size, runtime
and package ABI. The source retains `profile extbase.`. The board selects
an ISA feature set, memory limits, devices and asset formats. A headless
app built for a common ISA should run on more than one compatible board.
The loader must check any additional requirements before entering the app.
The developer experience should match an Arm64 Portable build. Each platform
gets its own image and compatible service implementations.

Keep the existing Portable build and output intact.
The SDK should distinguish the build host from the target ISA.
The cross-build should
report the selected compiler and runtime, ISA, linked memory size, stack
and heap assumptions, service requirements, resident assets and disk-only
bytes. A failure should identify the first unsupported import, unavailable
service or exceeded limit. Installation into a disk image is separate from
provisioning a physical SD card.

Use the [existing QOS architecture](2026-12-15-QOS-ARCHITECTURAL-CONSTITUTION.md).
Actors own devices, the namespace resolves service URLs under grants, and
the loader starts packages. Only drivers know register addresses. The SDK
should let applications request graphics, input and storage without testing
for a particular FPGA. Existing applications may need a one-time migration
to portable APIs and explicit integer widths. After that, the build target
should select the implementation.

## What works separately

| Evidence | What it establishes | Remaining boundary |
| --- | --- | --- |
| [RV32 System and process images](2026-11-18-RV32-SYSTEM.md), [native image checks](../tools/native-image-check.sol) | RV32 code generation, ELF32 relocations, loader checks and process fixtures on QEMU | A cross-build from an installed SDK running on the new HDL board |
| [Spectre-84 System boot](2026-11-19-SPECTRE-SYSTEM.md) | The Tang Nano booted System.qa from SD, opened QLog and accepted input in the text launcher on Simple-Risc | The new HDL processor with graphics and OS interrupts together |
| [HDL Spectre-32](https://github.com/hyperswine/hdl/blob/eeef898570c3cdb0cb4df0b5c75f1e09f09794fd/boards/tangnano20k/spectre32/README.md) | Machine-mode traps, timer, interrupt controller and board I/O exist in HDL | The improved processor in the graphics build needs equivalent support |
| [HDL stream54](https://github.com/hyperswine/hdl/blob/eeef898570c3cdb0cb4df0b5c75f1e09f09794fd/boards/tangnano20k/gpu/scene/builtin/README.md) | Bare-metal Builtin firmware drives the GPU, SDRAM and 1024×600 HDMI | ExtBase allocation, scheduling, graphics sessions and applications sharing RAM |
| [Project validation](../tools/qos/project.fpr), [SDK build](../tools/qos/build.fpr) | The ordinary project path selects QOS Portable and the current standalone app path expects AArch64 platform files | Native RV32 compilation, linking and packaging through the same SDK command |

Source context includes the QOS [compiler pin](../fprisc.lock.json) at
`f1324ae0`, the local FP-RISC checkout at `2115a634`, HDL `eeef898`,
GUI shell `a0d3c5e` and the local Terra II tree based on `04c5611`.
The local game and graphics experiments include uncommitted work. These
revisions have not been qualified as a release set.

## Roadmap

M1 and M2 can proceed independently. M3 joins them. Start measuring
Terra II's headless footprint during M1 so the hardware design has a
real application budget before committing to a memory layout.

### M1. Build a real ExtBase package with the installed SDK

Start with the [native process builder](../tools/build-process-app.sol),
[ABI selection](../tools/native-abi.sol) and [loader](../loader/process.c).
Expose their RV32 path in the SDK. Ship the matching compiler, public
modules, cross-link inputs and runtime together. Keep the compiler target
and Native system selection explicit. Pin the calling convention, supported
instructions, native ABI and message layout in the build record.

**Pass when** a standalone counter project builds from a clean directory
using only the installed SDK. On Portable and RV32 QEMU, it spawns an
actor, sends a typed request, allocates a list, waits on a timer and saves
a value through Files. Kill and relaunch it, recover the value, and check
a denied write. Reject a wrong-width or incompatible ABI image before
entry. Keep the current RV32 and RV64 process tests passing.

### M2. Boot QOS on the HDL computer

Start from the working Spectre-32 machine interface and compare it with
the [improved core](https://github.com/hyperswine/hdl/blob/eeef898570c3cdb0cb4df0b5c75f1e09f09794fd/components/improved-rv32imac/core.fpr).
In stream54 the core's scene option enables the graphics extension. It
does not supply machine-mode interrupt inputs. The triangle front end
occupies the PLIC address range and video uses the former sound slot.

Restore trap entry and return, machine CSRs, software and timer interrupts,
external interrupt delivery and idle wakeup. Reserve distinct GPU and
display addresses. Publish one tested register map for HDL, boot ROM,
linker and QOS. Add a board description beside
[Spectre-84](../bsp/spectre84/board.json). Start with QLink input and
console, SD block access and a headless boot. Keep the old graphics and
Spectre images as independent regression targets.

**Pass when** a volatile FPGA load boots System.qa, reports the expected
memory bounds, takes timer and UART interrupts under load, opens a test
QLog volume and resumes after an idle wait. Verify timer rate, traps,
interrupt acknowledgement, instruction support, routing timing and
resource use. Record which CPU implementation passed.

### M3. Launch the same package on physical hardware

Load the M1 package from a test volume using the Native process loader.
Keep the shell and the application independently replaceable. Exercise
the granted service handles across the process boundary. Measure peak
resident bytes, stack and heap use, free memory after exit and time to
first response. A development UART loader can shorten the iteration loop.

**Pass when** the same compatible RV32 package runs on QEMU and the board,
persists the counter across restart and completes 100 launch/exit cycles
without a downward trend in free memory. Replace only the app and verify
that saved data survives. This is the first usable `riscv32-qos` release
candidate for headless programs.

### M4. Share SDRAM with a Native display service

Bring up HDMI scanout first, then text, clipped rectangles, images and
page flips. Give [Graphics.qa](../programs/mods/graphics.fpr) ownership of
the display and DMA buffers. Reuse the existing frame and input protocols.
Define a bounded queue, a frame-completion signal and a release path for
an app that exits mid-frame. Keep a front buffer valid under memory
pressure. A renderer may repeat a complete frame while the app is busy.

**Pass when** the M1 counter draws and accepts input on both backends
from the same source. Test clipping, glyphs, focus transfer and reclamation
after a client fault. While reading SD and handling input, measure scan
underruns, frame latency and peak memory. Compare known frames with a
software reference and confirm a readable picture on the physical panel.

### M5. Start Main and launch another application

Build the standalone GUI shell against the new SDK. Its current HUD,
layout, focus and input logic are reusable candidates. Audit its private
`mods/*` imports and cooperative plugin assumptions. Provide a supported
launch/session adapter for Native processes. Keep privileged shell policy
in the shell and ordinary app APIs in the SDK. Start with one foreground
app and suspend or release inactive surfaces if memory requires it.

**Pass when** Main discovers independently installed Clock and Files
packages, launches either, routes keyboard and pointer input to the
focused app, closes it and returns to the launcher. Repeat with a refused
grant, a bad image and an app that runs out of memory. Main must recover
without rebooting or losing another app's data.

### M6. Make Terra II portable and fit its assets

Run the simulation without graphics first. RV32 tagged `Int` has 31
signed bits. Terra II's random generator in `src/prelude.fpr` uses
`1103515245` and modulus `2147483648`, and its entry point uses the same
modulus for the seed. Define the intended arithmetic with explicit widths
and conversions in shared code. Check seed storage, time wrap, replay
serialization and AI tie-breaking. Have the SDK diagnose unrepresentable
literals at their source locations.

Then extend the SDK's game runner and graphics service. Terra II currently
passes a list of mesh strings at startup through
[the game runner](../programs/mods/gamerun.fpr). The local mesh modules
contain about 7.4 MiB of coordinate text. Loading them eagerly would consume
nearly all board memory. Compile assets offline into indexed, quantized
meshes with several levels of detail. Keep names stable, store inactive
assets on disk, load bounded working sets and retain static resources
across frames. Expose this through a public game API so a project can migrate away from
private `mods/gamerun` and `mods/sfx` imports once, for both targets.
Resolve assets through the package's granted resources.
Move music to streamed storage or declare an explicit silent configuration.
Select viewport dimensions from the display service.

**Pass when** fixed-seed matches agree on actions, state digests and
save/resume results across Portable, RV32 QEMU and hardware. Measure AI
turn latency and peak memory on the board. For graphics, compare silhouettes,
unit identities and HUD legibility at several distances. Check the largest
tile list as well as total triangles. Exercise a full board and effects,
including a documented fallback when the requested detail cannot fit.

### M7. Launch and play Terra II from Main

Run the actual ExtBase update loop, AI, input, saves, HUD and rendering
together. Preserve the 40 ms game tick independently of display refresh.
Record worst observed tick delay, input latency, AI decision time, frame
intervals, missed refreshes, scan underruns and peak resident memory.

**Pass when** a player can launch, take turns, save, quit to Main, relaunch
and finish the match from the save. Require the same game source on
Portable and Native. Report a playable result separately from the stretch
goal of one fresh frame per refresh. A rotating fixed position alone cannot
pass this milestone.

## The memory decision

The board has 8 MiB of SDRAM. The current stream54 layout reserves 512 KiB
at the bottom, two 2.75 MiB command directories and two 1 MiB scanout
slots. That layout leaves no OS allocation. The earlier small-memory
System.qa run reported 3.9–4.7 MB free in QEMU with an 8 MiB map. It did
not include this GPU or a graphical application.

First measure actual image segments, stacks, allocator peaks and driver
buffers. Prototype the following partition as a **fit test**, with all
costs charged exactly once. It is not a measured allocation.

| Consumer | Trial budget |
| --- | ---: |
| System image and resident services | 1,536 KiB |
| Foreground code and static data | 1,536 KiB |
| Shared runtime heaps, actor stacks and messages | 1,792 KiB |
| Two indexed scanout buffers including alignment | 1,280 KiB |
| GPU commands and bin metadata | 1,024 KiB |
| Resident assets and staging | 512 KiB |
| Reserve | 512 KiB |
| **Total** | **8,192 KiB** |

Two tightly packed 8-bit 1024×600 buffers require 1,200 KiB. Using the
smaller slots requires changes to address selection and DMA alignment.
Replace the fixed per-tile allocation with a bounded pool or stream
batches. The tuned Blackpine host reference peaked at 2,807 tile commands.
At 128 bytes each that is about 351 KiB per directory before metadata.
Two such lists would fit the trial budget, but this example gives no
upper bound for other workloads. Check capacity before writing, preserve
draw order and never let overflow reach application memory.

If the measured system and minimum foreground app cannot coexist with
scanout, stop increasing graphics detail. First test a single command
directory and releasing the shell's surfaces. If still over budget, publish
a smaller supported capability set or select a larger-memory board. Keep
the same application and package contracts.

## Performance baseline and decisions still open

The 21 December stand-alone Tang Nano experiment used a saved Blackpine
position, eight units, two headquarters, Blender-reduced original meshes
and a simplified board. At 54 MHz the 3,175-triangle version delivered
1,536 fresh frames in 1,536 refreshes across two ordered and four shuffled
camera laps. The 3,451-triangle version missed one refresh. Scan signatures
matched the reference, and one 45-degree framebuffer readback per version
matched all 614,400 indices. At the current HDMI timing, full refresh is
59.363 Hz. These are local graphics measurements with no QOS kernel,
game simulation or live HUD. The separate experiment archive is
`Blackpine-Blender.zip`, tuned pack CRC32 `0798d835`.

Before declaring support, settle three questions with the measurements.

1. Can the improved core retain timing with machine mode and the GPU
   enabled, or should the first combined image use the Spectre-32 CPU?
2. Can Main remain resident with the largest supported app, or should
   the OS restart it on app exit? Measure both paths and startup latency.
3. Which limits belong to the board description and which are negotiated
   when opening a graphics session? Specify minimum capabilities, explicit
   degradation and errors for unsupported requirements.

For each milestone record the SDK, compiler, runtime, QOS, application and
HDL revisions, board profile, bitstream and package hashes, test inputs and
results. Distinguish host, emulator, hardware counters and panel observations.
Keep [QOS Native timing evidence](SPECTRE-NATIVE-PARITY-AND-TIMING.md)
separate from observed frame averages.
