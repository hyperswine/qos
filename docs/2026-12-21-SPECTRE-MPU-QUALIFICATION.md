# QOS Native on Spectre-MPU

## Qualification result on 22 December 2026

The seven proposal checks passed across the development profiles below.
The Tang Nano 20K ran a real Terra II Classic match from Main over HDMI.
The game kept its logical 40 ms steps but ran behind wall time. A fresh
render every refresh remains out of reach. The SD boot and the RAM
desktop and game sessions were separate tests. No single SD image
contains all of them.

| Gate | Decisive evidence |
|---|---|
| M1 installed SDK | Portable and RV32 QEMU recovered 1, saved 2 and rejected an unauthorized write. All six two-hart RV32/RV64 process regressions passed. |
| M2 machine | System opened its QLog from SD. Trap and wake tests passed under SDRAM traffic, with 128 UART claims and 128 completions. |
| M3 independent processes | After 10 warm-ups, 100 launches gave identical first and last ten-exit median free bytes. App replacement preserved data. See the [cycle measurements](spectre-mpu/counter-110-abi8.csv). |
| M4 display | Counter input, reference frames, focus, SD pressure, client failure and physical readability passed. The final idle check waited 75 seconds before connecting. |
| M5 Main | Clock and Files accepted keyboard and pointer input. Main recovered from three failures and the note remained intact. |
| M6 simulation and assets | 46 plans and state digests agreed across Portable, virt32 and hardware. The full board displayed at all three detail levels. |
| M7 interactive match | The player deployed a unit, saved turn 2, exited to Main, resumed and finished at 0/22 on turn 6. See the [hardware log](spectre-mpu/classic-uart.txt). |

See the [board setup](../bsp/spectre-mpu/README.md) for build and load
instructions. The [local source inventory](spectre-mpu/source-files.sha256)
lists SHA-256 values for changed source and test inputs relative to the
parent of the participating worktrees, including the pre-existing Terra II
source changes that the port used. Historical runs retain their own
artifact identities below. This is development qualification of a series
of matched builds. The message ABI increased after the long M3 run.

## Reproducing the port

The source inventory above is a snapshot of the original qualification
run. Later GPU, desktop, paging and handoff trials changed those files.
The published Classic port also excludes the separate weather and
balance experiments present in the test workspace. The recorded board
timings and artifact hashes apply to the builds identified in each trial.

For the RV32 runtime, use FP-RISC commit
`90cd2f39` in `FPRISC_ROOT`. It includes the process and memory changes
on top of the locked compiler source at `f1324ae0`. The compiler binary
can still be built from that locked revision. Use the GUI shell revision
recorded in the QOS submodule and the HDL sources from `265f300`.

## M1 · Installed SDK counter passed on Portable and RV32 QEMU

On 21 December 2026, a development SDK staged from the local
`spectre-mpu-native` worktree built [the counter](../tests/sdk-counter/main.fpr)
from a directory containing only that file and its [manifest](../tests/sdk-counter/qos.toml).
The default build used macOS arm64 Clang and lld. The RV32 build also passed
with only /usr/bin and /bin on PATH, no FP-RISC or QOS variables, and an
empty project output directory. The installed compiler, public modules,
GNU assembler and linker, libgcc, link script and single-hart runtime came
from the SDK. Both build orders produced identical package hashes.

Reproduce from the QOS checkout with its locked FP-RISC compiler, elfqar
0.2.0 and GUI shell sources. Set FPRISC_ROOT to the compiler checkout,
SDK to a new absolute directory and CROSS_BIN to the directory containing
riscv64-unknown-elf-gcc, as and ld. The test kernel and QEMU are test
infrastructure. Neither is needed to compile the application.

```sh
"$FPRISC_ROOT/fpr" sol tools/build-host.sol plain "$PWD/qos/qosp"
"$FPRISC_ROOT/fpr" sol tools/stage-portable-sdk.sol --fprisc "$FPRISC_ROOT" --compiler "$FPRISC_ROOT/fpr" --rv32-bin "$CROSS_BIN" --output "$SDK"
"$FPRISC_ROOT/fpr" sol tools/sdk-counter-check.sol "$SDK"
"$FPRISC_ROOT/fpr" sol tools/native-image-check.sol rv32
"$FPRISC_ROOT/fpr" sol tools/native-image-check.sol rv64
```

In the standalone project the commands are

```sh
"$SDK/bin/qos" build
"$SDK/bin/qos" build --target riscv32-qos --board tangnano20k
```

A typed Increment request builds and folds a two-element list after
sleeping for 10,000 microseconds. The fixture uses a namespace grant for
`/services/files/counter rw` and requires the exact denial for a write
under `/services/files/other`. Portable starts the Files hub offline and
launches the worker under a fresh PID. The QEMU supervisor validates the
manifest and grants before entry. The first process stays alive after
saving 1. The host killed it with SIGKILL and the virtual board reported
one actor killed by Sys.killPid. Both recovered 1 and saved 2. The kernel
also read back 2 directly and verified the other record was absent.
QEMU ran virt32 with one hart, 256 MiB RAM and a fresh 8 MiB QLog.
The separate two-hart regression matrix passed image, refusal and
wrong-width rejection before entry for both RV32 and RV64.

The RV32 file is 382,250 bytes with 606,952 linked resident bytes before
placement, stacks and dynamic allocations. The initial stack is 16,376
bytes. The hart uses rv32imc_zicsr_zifencei and ILP32 with native ABI
500002023, actors 7, memory 4 and messages 2. The runtime uses the
single-hart atomic shim because the app heap is outside the FPGA's atomic
window. The 7 MiB build check rejects an impossible image. A smaller
image can still fail placement. The SDK is a local development build.
Public distribution of the bundled GNU tools needs packaging and license
review. This table supersedes the first emulator build. Board testing
exposed two portability issues. The counter now uses append and latest
on QLog v2, and native processes call the host kernel for time and
console I/O. The earlier process runtime polled the virt UART line status
register on the Tang Nano and stalled after saving. The shared boot
layout change requires rebuilding both sides.

| Input or artifact | Revision or SHA-256 |
|---|---|
| QOS base plus local changes | e371fcb8315eda2276ffa747061bd75b8a37f000 |
| FP-RISC | f1324ae0fe05bf8907f57491040e2c383080c99a |
| Compiler | 29136f8aa07f6294cca1659df5e407e3bc174950c41d6c3959d11696075b0c6b |
| SDK inventory | 888b766ff20c1309daa99f3d73690d4500a75aad78c771c8bb204ab6e500f19f |
| runtime.o | 2b27b347cdf6194004bfdd8b43d70336b1cd79139ed5c2d29cf5a8a83f965949 |
| main.fpr | 5cb9212216568e3b84f7e65056e253845951278b4a6a4818d8c8c9aceb565881 |
| qos.toml | fd1c554c243fe79de9e975f3703c18e561728156b501cabbce71932154edbf53 |
| Portable counter.qa | e1071fa41846458e6870ed41a8fbac067677e39672de15eb24b5102c13d49bb5 |
| RV32 counter.qa | a1b8304a682255a9c1ef6928045ca4077f372b7c23d2f426da8ce2a783289ca0 |
| RV32 QEMU test kernel | 9cd09e345d584bffb2f8143d260d4ae59d39c19f96bfff086b2faa6bcb920cc8 |

### Early Terra II footprint check

The full headless game test in the local Terra II tree based on
04c5611ea374cc2cf21fa5e193d28a57ef4300e0 hit the Tang Nano size limit.
The same source built for virt32 with 8,481,732 bytes on disk and
8,618,712 bytes linked resident. That exceeds all 8 MiB of SDRAM even
before placing QOS. These numbers include the extensive headless tests.
The next measurement needs a minimal driver importing the real game loop.
This initial run tested the build only. See M6 for simulation parity and M7 for gameplay.

* The sorted source-file SHA-256 listing for src and tests/headless/{game.fpr,qos.toml}
  hashed to 2ef9d08c2de93ed7ef32d084bbd74b7fe1c190546f0a3166f0c31145f52527de.
* The virtual board package hashed to 17edeb992f824e46990b1fc17955884d3671d26765a8742e33780dc6fc623532.

## M2 · Tang Nano 20K bring-up

The CPU is HDL components/improved-rv32imac, the multicycle core with machine interrupts and
the scene extension. HDL base 09ec1089809de756bfe45033a1df948a913ee1e1
plus local map changes produced byte-identical board and CPU RTLIL and
SD boot ROM to the original hardware trial. The shared map separates
PLIC at 0x0c000000 from GPU registers at 0x10004000 to 0x10006fff.
The UART ROM and SD ROM are different SRAM builds.

* The RAM-only probe ran on the UART ROM build. A 108,000,074-cycle
  workload took 2.0097 s including USB reporting latency, consistent with
  54 MHz. It completed 1,213,508 SDRAM write/read iterations while servicing
  2,001 timer interrupts including the initial idle wakeup. Maximum observed
  lateness was 439 cycles. WFI resumed after 540,470 cycles for a 540,000
  cycle deadline. UART source 10 produced 128 claims and 128 completions
  for 128 sequential A through Z bytes repeated at 8 ms spacing. There
  were no overruns. One software IRQ, ECALL, EBREAK, illegal instruction,
  compressed add, multiply and AMOADD.W in private SDRAM passed. This is
  a directed test, not an exhaustive ISA suite or a worst-case bound.
* The restored SD SRAM build read 2,028,640 bytes with CRC32 c6a3f346
  in the fourth boot on the test QLog, restored the four permission
  decisions and opened TUIAppLauncher. Three sampled 1024×600 scan
  signatures matched the UART reconstruction at 7f6d5304, 9c6b7d02 and
  e8e90b7c with zero missed lines in those samples. The owner had
  previously confirmed a readable launcher with HelloProc on the panel.
  The HelloProc archive is a placeholder. This is an ANSI mirror.
* The final nextpnr route log reports 14,071 LUT4, 7,197 DFF, 38/46 BSRAM,
  45/48 MULT18X18 and both PLLs. The timing JSON gives different LUT and
  DFF counts (13,190 and 6,621). The route log estimates 79.01 MHz for
  the 54 MHz system and 133.28 MHz for the pixel domain. The HDMI clock
  runs at 48.6 MHz. These are route estimates and configured clocks.

| Artifact | SHA-256 |
|---|---|
| UART SRAM | 06b5afd8d13c30f187c3ad6a109bec6b9ca96c910255b3907209dc04e73956fc |
| Probe | 54e54b7f0756ef2b5ec488fe0085eef46a9e24afec09c749a67258fecb37db04 |
| SD SRAM | a1bc281cadff95b99a18206b44abcebd80b201eaf6dd5361af1d96ba59fe5d3a |
| SD ROM | 2e1a65effc883a4a466b22adc04ddea835c0fff6f620bd4717d8ea40f9e2aa54 |
| Board RTLIL | 1684a2491231c852c21d5b9d4fbdc01fa66f9823b817cf1769c5db77d3097590 |
| CPU RTLIL | 31d2dd43b77685b9aaf153ccd67d2d2c54e56871b6737f6bf0508df53970e97d |
| On-card kernel | e700d5cfc862e66d8c37411aff90a5592138d9b21b5f47335c88b7f4d2cc1efb |

### Integrated kernel and memory report

The [board build](../bsp/spectre-mpu/README.md) produced a 2,032,456-byte
System kernel with SHA-256
5f4d5cf2219da0cfc6dcf74352feed1f46b0ee0441cb0ca226a005e561e6c64b.
The UART RAM stage verified CRC32 2e5ec626 and entered it. The physical
board reported the same bounds as the ELF symbols.

```
MPU heap 802044d0..806f0000 stack 80700000 scan 80700000
```

The first console connection used qhost's default Spectre-84 divisor and
produced unreadable bytes. Reattaching with the Spectre-MPU serial setting
recovered QLink without rebooting. System reported boot 5 on the existing
QLog, four remembered grants and the launcher with HelloProc. The newer
kernel ran in RAM. The SD slot still contains the previously verified kernel.
Together the two boot paths and the directed machine probe cover M2.
The toolchain still warns about RV32 shift widths, bounds in one-hart
runtime code and a writable executable load segment. Treat these as
bring-up results, without a claim of production isolation.

## M3 · Physical process tests

On the same Tang Nano, the test supervisor loaded the exact M1 RV32
package through Files from a 1 MiB RAM-backed QLog. The shell code and
the package are separate artifacts. The kernel installed the declared
Files grant for a new PID, observed the saved 1, killed one live actor
and reclaimed the image. A fresh PID recovered 1, saved 2 and reported
the exact denial for the other namespace. An independent read confirmed
2 and the absence of the protected record. This demonstrates persistence
across process restarts. The volatile test volume is lost on power-off.

The CRC32 of the transfer was 4e00e621. With the heap at
800fa110..806f0000, 6,041,600 bytes were free before the cold read,
4,018,176 after reading the archive in 16,203 ms and 3,420,160 after
placement in another 8,709 ms. Time to the first observed save was
9,689 ms from the start of placement. The supervisor gives the large
archive read 120 seconds. Small service calls retain their normal deadline.

| Artifact | SHA-256 |
|---|---|
| Counter supervisor | b1157cb01ac5efa4185d1084462ec56b7cdc834a72799f14e9413b2e70a1aeec |
| RAM stage | 7e4be7218f9724b4bccad26b6f6e7bc6786dfe9cbf2c384ade10df47d39cde49 |
| 1 MiB test volume | 24ca8c38b6f30f0c3158d19a04892ae4e4a7ebe62b06a0ff67be3d8d733b93ee |

### Repeated launch test design

The [supervisor](../tests/countersoak.fpr) holds the archive warm, parses
its manifest, grants a new PID, verifies and relocates the image, waits
for a typed result, revokes the grant and waits for zero resident images
on every cycle. Each application invocation also starts its own worker.
The measurement starts with the value 1 so the first-save sleep does not
dominate the observations. The two MiB volume has room for the entire
append history. The 64 KiB boot stack sits below 80600000.

[Allocator measurements](../bsp/spectre-mpu/metrics.c) start immediately
before the archive read. The high-water mark samples buddy usage after
successful wrapped allocations. It includes images, kernel services,
actors and warm allocator caches. It excludes the fixed kernel, boot stack
and volume. It can miss transient allocations internal to realloc.
The stack watermark samples the deepest touched byte of a guarded actor
stack. Aggregate stack reservations already count toward buddy usage.

The FP-RISC scheduler at f1324ae0 keeps every published actor control
block alive. The actor value is the block address. Reusing a dead
actor's address could silently route a stale message to a new program.
The permanent identity and channel recycling rules are in runtime/actors.c
and docs/2026-11-11-ACTOR-DEATH-COSTS.md in FP-RISC. A single-hart RV32
QEMU allocation trace found new 16 KiB blocks containing dead actors
while the number of reserved stacks stayed constant. A separate QEMU run
with the small-board slab sizes, obsolete grants removed and QLog slack
reduced to 8 KiB still fell from 131,031,040 bytes at cycle 2 to
130,916,352 at cycle 100. All 100 replies and final file checks passed
there. The QEMU test kernel SHA-256 was
9df3cc216d5e24e3db9b1c5991639f6a7ce3744f247b33c36299510920481344.
The tighter QLog policy is opt-in and the existing services that use
pinned modules retain their original implementation.

| Artifact | SHA-256 |
|---|---|
| First 100-cycle supervisor | 75034eb46c5486b52a9fdfa647e02c2a3eb3ff5ba35a20beff64c85af9addc7a |
| RAM stage with 2 MiB support | f46f7e25f979a023e4b492c230f003736633e8255c8663f7ec27b6f7ed590637 |
| 100-cycle volume | f6774d7e039d6f0f6e6edad948f601a6620049f09f419483e8fc52f9c86962f2 |

### First physical 100-cycle result

**Functional pass, memory failure.** The transfer CRC was d3fb138a. This
run preceded the namespace and QLog changes. All 100 replies reported the
expected increment and denial. The supervisor verified a final value of
101 and no forbidden record. The median free bytes in the first and last
ten exits fell from 3,198,976 to 3,051,520, a loss of 144 KiB. See the
[per-launch measurements](spectre-mpu/counter-100.csv).

| Board metric | Result |
|---|---:|
| Allocator arena | 5,214,208 bytes |
| Peak observed buddy usage | 3,211,264 bytes |
| Deepest actor stack watermark | 3,192 bytes |
| Peak total stack reservations | 163,600 bytes |
| Cold archive read | 16,433 ms |
| First reply after starting placement | 9,384 ms |
| Placement median / p95 | 8,710 / 8,768 ms |
| Reply median / p95 / worst | 9,263.5 / 9,366 / 9,422 ms |

Placement includes manifest validation, grant setup, image checks and
relocation. Reply time includes placement. The caller measures time
through receipt of the process result, before withdrawing its grant.
Each sampled exit is after revocation and image teardown. The CSV
SHA-256 is ae47cbf8bf674c921057695823a5f60dcf637ebbf033cd0ee6c4d3a0cc8ab612.

A subsequent RV32 QEMU run kept the first and preceding root handles.
While the next placement was live, neither retired identity matched the
new one, both reported dead and both refused a send with "dead actor".
All 100 replies passed. The test kernel SHA-256 was
842d9dcb07465b6f3f7af192ecd2966e6d90fb307c2a62505f02b90898a2c561.
These additional handle checks were introduced after the first board run.

### Independent application replacement

The [upgrade supervisor](../tests/counterupgrade.fpr) mounted one
2 MiB QLog containing counter.qa and a staged update. The replacement
changed the version to 1.0.1 and the response prefix to counter-v2.
The installer updated only apps/counter.qa. The supervisor then read that
path again, verified its version and ran the new image with the original
Files prefix. The RV32 QEMU run recovered 1 and saved 2 with the protected
record still absent.

| Artifact | SHA-256 |
|---|---|
| RV32 replacement | d680259c01ccad8d742ec466d434a0a6dc9cccf90432a1223e040ef987cd53e4 |
| Test volume | 7407f7bdaf039d7856477ea50c5f000b3defff84992ceecf4f06990b72e844ee |
| RV32 QEMU supervisor | e5f87c067384aa68f73fa2bd12bda15b497a5884a6ec46123024e6c734ff8c75 |
| Spectre-MPU supervisor | 48fb7441739698cc26cadd1793bfc6acee67d5ee626158f8907b66df6a9c4882 |

The Tang Nano verified CRC32 584248b6, reported a 5,173,248-byte
arena, killed one actor after the first save and installed 382,258
bytes. In the same session it loaded 1.0.1, printed
`counter-v2: recovered=1 saved=2 denied=yes` and reported
`counterupgrade: HOLDS`. The test verified both records directly. No
physical SD writes or kernel changes occurred during the upgrade.

## M3 retest with the experimental single-hart runtime

These are separate builds at the same QOS base. FP-RISC is a local
worktree based on f1324ae0 with FPR_PROCESS_HANDLES. Only the runtime
changed. The compiler digest is unchanged. Set QOS_PROCESS_HANDLES=1
during SDK staging, SDK verification and System builds, and point
FPRISC_ROOT at that runtime tree. The package uses actor plane ABI 8.
Keep the original ABI 7 build for older kernels.

A nonzero-PID actor uses a monotone immediate identity for both the
mailbox address and the sender key. Retiring a quiescent PID is an
explicit supervisor operation after revocation and image release.
It leaves system actors, failed actors with diagnostic text and pinned
records alone. The supervisor retains both the first and previous
handles, checks they are distinct from the new root and verifies that
neither accepts a send. A lookup for an expired identity reports death.
The test exercises two actors per launch, including a typed worker call.

The installed SDK ran the same standalone source on Portable and
virt32. Both recovered 1 after the first process was killed and then
saved 2. The attempted write outside the Files grant was denied.

| Build input or result | SHA-256 |
|---|---|
| RV32 toolchain inventory | 9dd49c6b441406d7c77cd3be4db2f47ca36446f17a79b43474887b8cebd9bc4f |
| Portable counter | a775e77723292cc36536aae90d4a0e800c7326d21b3bb6c00059757212a36cc5 |
| RV32 counter | ec2a631793eb6d7aa5f229c2a92ae0e919d9c6d246a126901e2d6d34b169dc8c |
| RV32 SDK check kernel | 866f9110062dc80bf30d3e1835d625609018b8299998c10f4af73c9a7a7df9a7 |
| QEMU repeated-launch ELF | 3c1b1409419da9787e2c6b0e4e2f5f9d5e7edccb9f00e85ec7b2943f163c9f23 |
| Repeated-launch test disk | 381af04e2339c6fbd85adad6969293f569fd857e3fa89b6f6087bfa2e1ad7221 |
| Board supervisor | eded3d9d18df6a6f01ebe934adc1753d1027cedabe4bf9aa4308f4ca441a7ef0 |
| Board RAM stage | d8f0604400f41f39df09900b08ed4a5cd7d947c7ca10ba836ca673847134bbfd |

The repeated-launch kernel disables message packing so a retained reply
does not keep a slab of unrelated messages alive. On QEMU, ten warm-up
exits followed by 100 measured exits reached 111. The median buddy free
space in the first and last ten measured exits was 131,076,096 bytes.
The cache held 163,840 bytes early and 131,072 at the end. The peak
observed buddy allocation was 3,043,328 bytes.

Longer runs also fill the **storage** budget. With the original append
semantics the 2 MiB volume filled on launch 175. A 4 MiB QEMU test
completed 300 launches with a larger history index. A separate experiment
using replace passed on QEMU, which upgrades to QLog v3. The board's
volatile volume correctly refused that operation on buffered v2. The
common counter keeps append semantics. The tests make no claim of
unbounded history or persistence through loss of SDRAM power.

### ABI 8 counter on the Tang Nano

The repeated-launch image listed under the M3 retest booted with transfer
CRC 228f3595. The board ran all 110 cycles, reclaimed 220 actor records,
verified the final value 111 and found no other/value. The first ten
launches warm up the services. [All 110 observations](spectre-mpu/counter-110-abi8.csv)
include the cold exits. The following statistics use exits 11 through 110.

| Measurement | Physical result |
|---|---:|
| Initial archive read, 384,478 bytes | 16,484 ms |
| Median placement | 8,760 ms |
| Reply median / p95 / maximum | 9,297 / 9,358 / 9,400 ms |
| Median exit free bytes, first ten / last ten | 3,219,456 / 3,219,456 |
| Exit free bytes, minimum / maximum | 3,219,456 / 3,235,840 |
| Cached bytes, first ten / last ten medians | 163,840 / 131,072 |
| Peak observed buddy use / arena | 3,031,040 / 5,185,536 |
| Largest actor stack watermark / peak aggregate reservations | 3,208 / 163,600 bytes |

This meets the measured buddy free-space criterion with the same archive
as QEMU. Live storage history still consumes space. The cache fell by
32 KiB as the log grew. This is a fixed-length test and the original
unbounded history is still subject to disk capacity.

The independent replacement test repeated under actor ABI 8. Transfer
CRC 4e3523c3 loaded an upgrade kernel and staged volume once. The kernel
killed one live actor after the original archive saved 1. It installed
the 384,486-byte update in the same QLog, re-read its manifest as
version 1.0.1, recovered 1, saved 2 and verified the protected key stayed
absent. The SD slot was untouched. This proves replacement within one
mounted volume, without a power cycle.

| Artifact | SHA-256 |
|---|---|
| 1.0.1 package | 69df2dffd879e9299b1da986aaba7c09ea12cdea42665935ac9399bbc31d11ad |
| Volume | 6a7f929bba6e8e8dee373bfd4e8886d968487139ff7208b489af2be0be95b1bd |
| Kernel | 97f624ee9da3afc82f4231e295c9e3faeb7c64ce07130ef2ea6df7aeed112fec |

## M4 · Physical Graphics.qa fixture

The 54 MHz hardware test linked [Graphics.qa](../programs/mods/graphics.fpr)
with a [board backend](../bsp/spectre-mpu/graphics.fpr) and used its
existing Dims, Render and Poll messages. The service owns two indexed
1024 by 600 pages at 80600000 and 80700000. Each page uses 614,400 of
1,048,576 bytes. A single reusable directory of 192 descriptors, each
128 bytes, starts at 807a0000 beyond the visible pixels. The GPU renders
128 by 60 tiles into its local buffers. It copies to the back page only.
The service replies after both the active and scanned page bits agree.
It drains a pending flip before another submission. A two-message static
mailbox and a 192-sprite limit bound work. The texture atlas supports
opaque 12 by 16 ASCII cells, solid fills and one indexed icon up to
32 by 32 source pixels. Client-controlled addresses never reach DMA.

The [reference](../tests/mpusurface.c) independently draws the test
pixels with CPU loops, the shared font and the synthesized palette.
The [descriptor test](../tests/mpudescriptor.c) checks both partial
four-pixel groups, clipping across tiles, UV offsets and resource limits.
Both compiled with macOS Clang and passed. On the physical board the
following readings came from the scanout unit and QLink.

| Operation | Reply ms | Completed frame | Scan signature | Missed lines |
|---|---:|---:|---|---:|
| Value 1 | 77 | 444 | 636a95d2 | 0 |
| Reject oversized image | 10 | 480 | 636a95d2 | 0 |
| Value 2 | 70 | 486 | 315887f3 | 0 |
| Ignore background client | 11 | 490 | 315887f3 | 0 |
| F1 selects second process | 82 | 505 | 636a95d2 | 0 |
| Kill client and regain focus | 78 | 515 | 315887f3 | 0 |

Both signatures equal the software reference. The driver alternated
pages 1 and 0. QLink delivered evdev Enter after 14 successful SD slot
header reads interleaved with polls. The kernel reported 331,776 bytes
peak buddy use from a 5,763,072-byte arena, plus the fixed image, stack
reservation and video region. QLink framed output was needed to preserve
the measurement lines once the host started sending keys.

| Artifact | SHA-256 |
|---|---|
| Graphics fixture kernel, transfer CRC32 6ecb93cd | 6946f983bda5b1b41b0b511fafe245988c87be2f59a18575e30435ae398d5fc9 |
| Palette | bf2dfaceffc65a6fd921e2d10005833ecab7666356ee0138a73acff966387f94 |

This is a fixture with a scripted scene, a second process and a forced
exit between renders. Independent package input and display on both
backends, fault during submission, memory pressure and a panel check
remain separate acceptance tests.

### Mid-frame failure under pressure

A second physical kernel, SHA-256
9ff1732f4d1f6f2ef4dcfe19dcd8dd8a3ec074a8cba76617aa1d4b06919c4992,
verified transfer CRC32 6670bf50. The client had successfully presented
Value 1. The [test](../tests/mpugraphics.fpr) then injected a failure
after 40 of 80 tiles in its next request, before committing the new page.
The test hook held artificial allocations through two scan intervals,
verified 636a95d2 and zero missed lines with 245,760 bytes left, released
those allocations and killed one live actor while it waited for Render.
The service discarded the partial frame. The original owner regained
focus and presented Value 2 in 85 ms. The final signature was 315887f3
and the cumulative missed-line count remained zero. Peak usage including
the synthetic load was 5,509,120 of 5,754,880 bytes. The test hook is
installed only in the diagnostic service. Normal submissions own a
complete immutable command list and can finish even if the requester
exits. The session is released if its reply cannot be delivered.

### Installed SDK graphical counter

[The graphical entry](../tests/sdk-counter/display.fpr) imports the M1
counter for its actual increment, actor request, Files operation and
denied-write check. Portable and Native use the same files and grants.
The SDK routes the same surface operations through the desktop GL walker
or the MPU's indexed backend. The Portable backend converts fills and
labels to scene2d entities. The board uses the 5 by 8 font atlas. The
reference signature test applies to the board pixels.

The macOS M4 Portable host ran the packaged application in a 1024 by 600
GLFW window. With a disposable 8 MiB disk, the first keyboard replay
reported value 0, evdev key 28 down, recovered 0, saved 1, denial, value
1 and a clean Files shutdown. A second invocation on the same disk
recovered 1, saved 2 and rendered value 2. The test used FPR_EVDEV with
two 24-byte little-endian input_event records, zero timestamps, type 1,
code 28 and values 1 then 0. This is host logging and render completion.
The desktop inspection tool could not select the GLFW window.

| Input or artifact | SHA-256 |
|---|---|
| Display SDK inventory | efeaa3aa8608d0cfe14ff21e3db5757bf55b7b941d01cfd01122f9f62cf3e50c |
| display.fpr | f91082c80ebd4e1a5f01d305a7609ebddf9a74c4c817d3a37de40d180c3fbe76 |
| display.toml | 9b4e6b7c4ba02faeb9986e83df56e04a9e02be033193b451ce230118a89092bf |
| Portable package | 651605e973b3ea2b97d35ca4a1b37de4f329c81d160d3ca22f618db60d725336 |
| RV32 package | 3ae2c8c836cc51c9801449bdf02818975663f73dc72397b2ae4064ddefaaf388 |
| RV32 supervisor | 9caa01b97ff190cd414b89981f293980227da49c6cbc29f4233b7241bba0ad33 |
| Test volume | 3aeeeae052e006c0ae1d87f9cd9b86049d8bf149a0e9d11fdb2fa4b860c61294 |

The Tang Nano used the matching SDK's 422,630-byte RV32 archive
(647,912 resident bytes before placement). The RAM loader reported
CRC32 eec7b6b1, heap 8010e4c0..804f0000 and a 4,067,328-byte arena.
The independent package displayed 1, received QLink Enter, saved 2 and
exited. The supervisor independently confirmed the value, denial,
315887f3 scan signature and zero missed lines. Peak buddy use was
3,063,808 bytes, leaving 1,003,520 bytes at that sample. The two
scanout pages and 1 MiB volatile volume are excluded from the arena.
The 22 December repeat used the same scene with the newer message ABI.
The panel owner confirmed that the title, value and Enter prompt were
readable on the 1024 by 600 HDMI display.

## M5 development profile

Main at a0d3c5e normally links the desktop through mods/plug and the
appwire plugin callbacks. Its shell also imports the QOS hub, jobs,
VM controls, policy editors and the Scene2D renderer directly. Those
interfaces assume shared plugin code and callback addresses. The native
entry in external/qos-guishell/native uses the public qos/session adapter.
It reuses shelllayout grid and hit testing, shellinput event adaptation,
the Graphics session and the QLog apps/index. This profile has one
foreground process and no overlapping HUD windows. Main selects a
capability profile and exits. System validates the actual package's
requested rights against the selection, reclaims the old PID and starts
one new process. Only Main's reply may select a package.

Clock at d83aaea and Files at 08a2faf built from their existing src
directories and qos.toml. The development SDK does not enforce the
0.9.5 release pin. The Native adapter runs init, update and view in the
process. It presents up to 192 sprites using a bounded traversal of the
desktop text labels and SDK row geometry. The private browser export has
an index containing /Notes and /Readme. Root-read permission projects
onto that read-only export. The browser cannot read other apps' storage.
The test payloads are the ASCII strings "Native note saved" and
"QOS on the Tang Nano" without line endings.

| Desktop artifact | SHA-256 |
|---|---|
| RV32 SDK inputs | b91804f15608d039c91146b9944d82648a90a2e44464e0e1a060f7a7c74b22a1 |
| Main | 504aea256c3acead0bf0fe732d905e08b1f82b864aa82c69df21ed984d8129af |
| Clock | 8ab5dd11ab2ce9e5f869e972801f982dbf2ccefbcd7c289d0f5998250d94f9af |
| Files | 08a165cb17fbfcd588c7c0e2e6c2d467ee2c466894ba99757b7ab74ec6c50e89 |
| 2 MiB split QLog | 7046aac605aaa858e0bbc11febfac60b771a857cffc0d759879568770181c387 |

The split RAM volume starts at 804a0000. It uses 1408 KiB below scanout
and the last 320 KiB of each page. The host test checks every mapped word
for continuity within sectors, ordering, alignment and separation from
the GPU descriptors, visible pixels and kernel. The UART loader and
block backend use the same address function. There are no SD writes.

On virt32 the original large RPC replies pushed peak buddy allocation
to 6,737,920 bytes. Reading the committed log directly reduced that to
4,706,304. A single-buffer read and releasing the archive before first
frame reduced it to 3,526,656. With the allocator ending at 80490000,
Files still failed to place because no contiguous image block remained.
Main did return. The current design reserves 640 KiB outside buddy for
a single borrowed input valid only during placement. Include that buffer
in fixed RAM when comparing the numbers below.

### Main, Clock and Files on 22 December

Both virt32 runs used the actual process packages and a test display
observer. With a 2,867,200-byte arena the maximum observed use was
2,056,192 bytes. The normal run observed Clock's stopwatch running and
the original Notes text in Files. The failure run checked the refused
grant, malformed archive and actor killed for exhausting its 32 KiB
limit before opening the same Notes record. Both returned to Main.

On the physical board the first attempted launch expired a Block request
during relocation. The supervisor now waits for the cold QLog scan before
placing Main. The host also needs to distinguish raw serial text between
separately delimited QLink packets. A host reconnect after Clock started
recovered the console without restarting the board.

* Normal volume, transfer CRC32 473de1ac. Main listed Clock and Files.
  Enter opened Clock, which received Space and a down/up pair at
  (200,180). Escape returned to Main. A click at (410,200) opened Files.
  It received Down and a click at (140,102). Escape returned to Main.
  Peak buddy use observed at process exits was 1,867,776 of 2,973,696
  bytes. All four exit samples reported zero misses.
* Failure volume, transfer CRC32 dd441d35. Enter refused the unauthorized
  Files write grant. A click at (410,200) rejected an unterminated QAR2
  table. A click at (760,200) killed the pressure actor while growing
  its heap at a budget of 32,768 bytes. After each failure Main reopened
  with the complete four-entry index. A click at (180,350) opened Files.
  Down and (140,102) presented the unchanged 17-byte fixture note, then
  Escape returned to Main. The desktop-test observer compares the exact
  label and emits a marker after the flip completes. Peak observed use
  reached 1,888,256 bytes. All exit samples reported zero misses.

These are QLink inputs and board telemetry. Physical legibility of these
screens was not independently observed. Each test used a temporary RAM
volume. Neither required a reset between foreground applications.

| Artifact | SHA-256 |
|---|---|
| QEMU normal ELF | 25e9c722165c3853995e77073789dc3055a6d09122683f0e940250dd44db7950 |
| QEMU recovery ELF | a6078d917baefa6942445dfb78d7ca94b817f90fbac24aee338e6c9adfc49301 |
| Failure volume | e5e4b9d0b815bcc75df02ec3e69dc0c2a28e2604a50ca994595c8baf9d141b4c |
| Normal board kernel | d914909c884660ca70ec60262050762ae69e587787d373bcdb14886195887750 |
| Recovery board kernel | e81fc124676f749b38adfde6f835b64c735c04663f75a96d83c166e112586498 |
| Recovery RAM stage | 4f95729886a47d4a4f43e4e6caa6931eeaf7657a6fb08920b98381a54e330346 |

## M6 · Deterministic Classic simulation on 22 December

Terra II base 04c5611ea374cc2cf21fa5e193d28a57ef4300e0 plus the
working source tree and RV32 changes. The SDK fixture in
`tests/riscv32/matches.fpr` plays Republic against Empire using
`AI.aiPlan` for both sides, side conversion, start/end rules and
`Ac.startAct` with accelerated animation completion. It logs the
complete plan and a rolling digest of every `Save.gameRec` snapshot.
For each seed the second run serializes and reloads after step 4.
The seed and its next LCG state select the two decks. RNG operations
use 15 low bits and 16 high bits with the legacy unsigned decimal format.

| Seed | Half-turns | Winner code | Final HQ |
|---|---:|---:|---|
| 1 | 13 | 1 | 5 / 0 |
| 2147483647 | 10 | 2 | -1 / 18 |

All [46 plans, board digests and four final results](spectre-mpu/terra-parity.txt) agreed across
installed Portable, virt32 QEMU and the physical 54 MHz Tang Nano.
The same RV32 QAR2 ran on both Native machines. On hardware, [planning](spectre-mpu/terra-ai.csv)
took 11 to 81 ms with median 17.5 ms. Six of 46 measurements exceeded
40 ms. This includes whole plans rather than just the first action.
Image placement took 42,981 ms. Total time from placement start to
process exit including verbose UART output was 83,770 ms. Buddy peak was
5,099,520 of 5,922,816 bytes, including a 4 MiB image block. Measured
stack high water was 5,256 bytes. The 2 MiB archive input was separate.
The test used the W loader with HDMI disabled and no storage grants.
It checks the snapshot codec in memory. Interactive saves, presentation,
input and real-time ticks are separate tests.

| Artifact | SHA-256 |
|---|---|
| Portable QA | c0ca8381f7684f9a21bfb78624e2de5b17082a8c969794020b6f183ec76464fe |
| RV32 QA, 2,057,323 bytes | 6285ab8f9d1bfbde76bf625ac0b89452878c50a8f6a7fad185f21de58bd7f31a |
| QEMU kernel | a0d8fd01cd5ecdc8c66ba475cbb51979e482761cc358691b29e2c0e5370291fc |
| Physical kernel, transfer CRC32 39157aa8 | f34a61361909d0bbc226ae294381f38515482bf3c1c74090f40bb3cfe82f66d3 |
| Trace, step and result lines with LF | 0b555a4fd7185ad797e96f86db76344ac089838d6062c1ea8e22b4a9839e1924 |

## M6 · Mesh qualification and target arithmetic

The 22 December development SDK uses the same pinned compiler as the
earlier tests. Its RV32 component digest is
`ef112f3c1295c81ada325aaf7596736ac68bc8a1224c1c59a263509913687895`.
The [project scanner](../tools/qos/rv32ints.fpr) advises when a decimal
Int literal will not fit the RV32 immediate representation. Larger
Int values can be boxed. This warning is deliberately non-fatal. An
installed standalone build warned at 37:9 for 1073741824, 42:12 for
-1073741825 and 43:8 for 00002147483648. Neither endpoint, a comment,
quoted digits, a digit-bearing identifier nor a decimal float warned.
The scan covers project .fpr files. It does not follow imports outside
the project or parse expressions inside strings.

Classic uses the public [play](../sdk/qos/play.fpr) and
[session](../sdk/qos/session.fpr) adapters. It gets the viewport from
Graphics, loads on demand through its own Files grant, keeps active
banks across frames and has no audio service. Each of ten banks holds
up to four unit records. The maximum was 1,721 bytes. All ten together
were 13,748 bytes. Concatenated in numbered order their SHA-256 is
`d71afb2e957f02f98ff01053954e88dcaa57660eb63388aa8d16859360dc1b6a`.
The loader caps a bank at 4,096 bytes, a model at 1,024 bytes and the
active cache at twelve banks. Missing models use a solid square.
The prototype provisions banks during installation on the volatile
disk. Reboot persistence of that disk is outside this test.

Terra II scripts/bake-classic.py projected 28,266 source triangles
into 33 distinct named model files. Each silhouette score compares
occupied pixels with the full projected source on a 64 by 64 grid.
The weakest identity was emp_vetsquad at every level. The text includes
ID and name because the far geometry alone loses important detail.

| Side in pixels | Triangle cap per unit | Total for 33 | Mean intersection over union | Minimum |
|---|---:|---:|---:|---:|
| 32 | 12 | 350 | 52.8% | 31.7% |
| 48 | 24 | 689 | 70.8% | 49.9% |
| 64 | 48 | 1,365 | 80.7% | 65.2% |

The [host binner test](../tests/mpumesh.c) rotates all 33 units through
20 occupied cells with text and flash bars. Maxima across these board
variants were 211 / 425 / 839 triangles, 22 / 34 / 59 commands on the
busiest tile and 686 / 999 / 1,594 commands over the screen. With all
20 units overlapping, high detail was rejected and low detail fit.
The service keeps the previous page on rejection. Depth is local to
each tile with a hard limit of 255 entries. Zero is reserved for clear.
The application retries once at low detail. Malformed mesh, capacity,
overlap, descriptor, split volume and archive restoration tests passed
on the Mac with AddressSanitizer and UndefinedBehaviorSanitizer.

The real full-board fixture used all four rows, alternating damage
and healing markers, the live hand and actual HUD. On 54 MHz hardware
all three detail levels loaded nine groups and acknowledged the exact
requested level. The maxima were 830 triangles, 58 commands on one tile
and 1,863 total tile commands, also seen in the virt32 observer.
The panel owner confirmed that the HUD and units were clear during
the sequence. This is a human observation across the sequence. The
silhouette numbers are offline comparisons, not panel measurements.

## M7 · Interactive Classic

The game runs as a separate ExtBase process using a Main tile. All
three runs used the same classic/classic.fpr and shared Terra II sources.
The Mac ran the Portable package in a GLFW window with evdev replay.
QEMU ran the RV32 package under virt32 with the actual tile binner and
an observer substituting for the GPU and keyboard. The physical Tang
Nano ran the identical RV32 package with actual SDRAM, GPU and HDMI
and QLink keyboard events from the host. The owner observed the screen.
No human playthrough or camera-based pixel comparison is claimed.

The test uses Republic versus Empire, seeds 1 and 110352. Main receives
Enter. On Native only, F9 through F11 request the three full-board
fixtures, then F12 restores the live game. Pressing 5, Enter, Enter
deploys Light Infantry, card 7. Stock falls from 2 to 0 and the hand
changes from [13,11,11,8,7,0] to [13,11,11,8,0]. Space ends the first
turn. Escape saves turn 2 and returns to Main. Enter reopens the same
installed archive. Turn 2 restores [13,11,11,8,0,9] and stock 2.
Five further Space inputs at ready boundaries let the AI play through.
Escape after the result returns to Main. Save storage survives
process exit on the same volatile volume. There is no power-cycle test
of the game save. The separate System boot test used SD.

The 40 ms simulation deadline advances by one period per step, even
after a long frame. The renderer coalesces poses while behind. An idle
player can leave the same complete image on screen. Poll-to-present
latency starts before the application reads a key. It excludes host
transport, queueing before the poll and panel response time. Counts of
refresh intervals come from successive 16-bit hardware frame counters
at completed flips. Subtract flips minus one to get repeats from first
to last flip. These include waiting for input. The separate scan-line
counter reports actual underruns.

### Iterations

* The first physical game used the regular policy and compact text HUD.
  It saved and resumed turn 2, then finished at -1/22 in turn 6. The
  resumed process fell 68,301 ms behind with a worst step of 1,593 ms.
  The basic path worked but was too slow. Its RAM transfer CRC32 was
  a825f97d. The RV32 package SHA-256 was
  `aa40730aad387d57e1d91c1a6d7e1db27e2ca1404c0bee7f480bf8122a37ae7a`.
* Using the existing greedy planner and indexed models, the second
  physical run reached 0/22 in turn 6. A player passing every turn
  produced the same outcome in QEMU and Portable. Resumed peak lag was
  27,825 ms, AI 28 ms and worst whole step 1,546 ms. Transfer CRC32 was
  f8492384. The RV32 package SHA-256 was
  `1c983da6e36c69ca8fcda01a5efdce9a18c0d3e209099e49e275416274ea0c70`.
* The final test starts via Input.begin before disabling decision
  review. Previously the title input enabled review on the following
  tick and human moves triggered a second planner. Classic still uses
  G.step, the action queue, turn transitions, animation and save codec.
  This test added an actual player deployment and the populated board.
  Classic is silent and uses the greedy opponent on both backends.

### Matched deployment run on 22 December

The [UART record](spectre-mpu/classic-uart.txt) joins the two host
sessions with LF line endings. The host timed out waiting for the first
exit message even though Main had repainted. Reattaching without a
reload returned the buffered saved-turn report. No second save or
reboot was needed. The second session ended at Main. The board, QEMU
and Portable agreed on every distinct ready-state hand, stock, turn
and HQ pair, including both sides of reload. HQ at human turns 1 to 6
was 22, 22, 22, 22, 15, 13 against 22. The Empire won on turn 6 at
0/22 on all three. These observations supplement the full headless
digest test.

| Physical measurement | Launch through save, with previews | Resume through finish |
|---|---:|---:|
| Logical ticks | 1,081 | 664 |
| Worst scheduled tick lateness, ms | 13,979 | 10,492 |
| Longest game step, ms | 43 | 127 |
| Worst AI decision, ms | 21 | 28 |
| Longest paint including Files and reporting, ms | 4,700 | 1,199 |
| Worst poll to presented frame including reporting, ms | 4,720 | 1,134 |
| Longest frame interval, ms | 23,260 | 5,846 |
| Acknowledged flips | 12 | 15 |
| Refresh intervals / repeats | 3,333 / 3,322 | 2,099 / 2,085 |
| Missed scan lines | 0 | 0 |
| Peak faces / commands per tile / total commands | 830 / 58 / 1,863 | 238 / 49 / 791 |
| Cumulative peak buddy bytes | 1,216,512 | 1,363,968 |

Preview holds of 10, 10 and 23 seconds are included in the first
column. The second column contains only gameplay. The 1,683,456-byte
buddy arena excludes the kernel, boot stack, QLog and reserved slots.
The 2,677,198-byte RV32 archive has a 2,702,624-byte resident image
within a 3,407,872-byte slot. Main has a separate 425,984-byte slot.
The display reads two complete 614,400-byte pages out of SDRAM. The
arena high water includes kernel services and live caches. It is not
a per-app allocation count.

QEMU reported worst late/step/input in ms of 0/8/201 then 6/4/201,
with 35 and 138 simulated flips. Portable reported 34/1/199 and
403/1/406, with 29 and 89 draws. The physical system completes a
turn-based match. It falls substantially behind real time even without
the preview. A 40 ms logical clock is not a 40 ms execution guarantee.
Neither a fresh image per refresh nor bounded real-time interaction
was achieved. Page retention is essential.

| Artifact | SHA-256 |
|---|---|
| Classic entry, Terra II base 04c5611ea374cc2cf21fa5e193d28a57ef4300e0 plus local sources | 20148c6b49d601157f91bb02873d03fe104bfff4eb8b438c31fd7744654ba112 |
| Installed SDK inventory | 42fe547fc0d7581541399ff903c20a43dd8186d05c67d5ca284024a92ece6629 |
| RV32 runtime.o | 7dc6032271d8fed61cc91e5950f14342e313e2363980ce3c6ae2acdc696aa011 |
| Portable Terra II | 3078e26161d601b25fc715dcb494052d321026aea045074ea8775ea60697b495 |
| Native Terra II | 1cdf6fb54edf9aa586961006f2291958baf06ac2da0c4baa157fb6710cd2af6e |
| Native Main, GUI shell base 6ba2c8582d612509baaf2e171f964dd315ea5a34 plus native profile | b43429785322d2f5765fe2fbbe2f11ecbad283c60a03fb24edcaadf9befd29a2 |
| QEMU kernel | a529b096b058b77314b829b8ff245ef27c85014a95374138106f75809ce5a59f |
| 54 MHz SRAM image, HDL 09ec1089809de756bfe45033a1df948a913ee1e1 with local changes | 06b5afd8d13c30f187c3ad6a109bec6b9ca96c910255b3907209dc04e73956fc |
| RAM stage | d6984e2a92d338877c5306bd8b892dee6175c1cca4ac9db9a2b90b85abd61792 |
| Spectre game kernel, combined transfer CRC32 1020cf6f | 8a78cf78b742eaee5f6f5bb65a2d817add9ca691f22ba6f44a2b4cecc8183a32 |
| G volume | 2c0381eb6d45ce3e29254a4df6b9ecad770be48150e368b848ad19b8e2d50762 |

## Compatibility retest, 22 December

Adding Model to the shared surface item changed typed message identity.
An older Main stopped progressing after placement against the changed
service. Message ABI 3 makes this a pre-entry error. The new virt32
kernel rejected the older Main at the native ABI check. Rebuilding Main
and Terra against the installed SDK yielded native ABI 500003023,
actor ABI 8 and memory ABI 4. M1 and M3 above are paired measurements
with the exact same headless package on both machines. The 110 exits
were recorded before the graphics ABI bump.

The fresh SDK counter passed Portable and virt32 kill, recovery from
1, increment to 2 and denied-write verification. Both the RV32 and RV64
two-hart process suites passed image, refusal and wrong-width tests.
The two desktop scripts repeated on virt32 with new packages. Both
returned desktop HOLDS, including opening the unchanged note after the
three failure cases. Their physical runs above used the earlier ABI.

[The clock test](../tests/mpuclock.fpr) exercised the transition at
1,073,741,824 ms and three overdue 40 ms ticks on the host. The Native
runtime itself refuses Sys.uptimeMs past the RV32 positive Int limit
of about 12.4 days. The arithmetic test does not extend that uptime.
The host seed test checked the legacy unsigned decimal round trip,
next LCG state, deck index modulo 37 and unsigned shift by eight for
0, 1, 1073741823, 1073741824 and 2147483647. It rejected 2147483648.

| Artifact | SHA-256 |
|---|---|
| Headless counter, Portable | eb83b77386b6ae421a496e8431b30b7f72d88953f9c4433f3f66a85625100930 |
| Headless counter, RV32 | ec9801e430aeb4a05a5c6bcb74bdb08445ba306ffa05018b221991df744dd2f1 |
| Counter virt32 kernel | eee931c691f9a3da3536409135d9a631be48d9a28086bf2950aa628866b20f6f |
| Desktop virt32 | 527178befc06f757c775cbee9c0485e4ae77b37d3836398bd2545435b1254fe7 |
| Desktop normal disk | 9bc74181a93092f5355e31efc1df8261e3df47b4055727f91a5b8897267b29c3 |
| Desktop fault virt32 | 37b8667f49fe2d7c7c0a1dd72fe4f991d3502de694926dac2df22ea127d7a5e9 |
| Desktop failure disk | 9651d1d8f4daa1dcf5098937d703e513e63b0b0dad53c248b8008af43e471de5 |

### Physical panel and late input

The owner read the title, value and Enter prompt on the ABI 3 counter
with transfer CRC32 458fa4c0. Leaving that counter without a host exposed
an allocation failure. The display remained valid, but a later QLink
HELLO received no reply. Repeating with a console attached captured
a failed message-slab allocation at 4,055,040 of 4,063,232 bytes.
A temporary allocation scope on the polling client alone did not fix
it. The standalone display build had inherited the unpacked messages
of the headless test. That kept whole 16 KiB slabs live for small poll
requests until service reclamation. It now uses the packed 4 KiB
configuration already used by desktop and game. Headless tests retain
their prior allocator settings.

On the same board, the final display transfer verified CRC32 d774b009.
The application showed 1 for 75 seconds with no host. QLink then
connected, Enter incremented to 2 and Files rejected the other write.
The kernel independently read back 2, verified scan signature 315887f3
and measured zero misses. Peak observed buddy usage was 2,801,664 of
4,063,232 bytes. The same app sources ran twice on Portable with evdev
Enter and a disposable disk, reporting 0 to 1 and 1 to 2 with denial
on both runs. A host codec test exercised raw bytes between complete
frames and the legacy shared delimiter. The 75-second run bounds this
observation. It is not a continuous uptime test.

| Artifact | SHA-256 |
|---|---|
| Final counter on Portable | 5ec47933a7441653225d3100bd082495b46abb802d6fd9d018727ffd5250f9c9 |
| Final counter on RV32 | 01b8329695f2189304566c0bc0f2fc4f34680e026ffc1ca3878644b21473b2f8 |
| Display kernel | 4a6db1b6d9566c9f936ca1e6ad664ded6081019df8fbd69c90a48d94e329da4e |
| Display volume | 0fd84521cc9d00bbf222f4aa8391a4331491650b8879724b8370d58f61395e81 |
