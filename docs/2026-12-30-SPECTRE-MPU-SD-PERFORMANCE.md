# Spectre-MPU desktop SD performance, 30 December 2026

## Tang Nano 20K at 72 MHz

Two fresh SRAM boots per build on the same board and slot 4 card. Values
are mean milliseconds. Negative changes mean less time. See the
[per-run counters converted to milliseconds](spectre-mpu/sd-performance.csv).
The last CSV field is in bytes.

| Work | Before | After | Time change |
|---|---:|---:|---:|
| Both pack verification scans | 13,071.85 | 11,363.51 | -13.07% |
| Launch Clock | 2,622.32 | 2,569.19 | -2.03% |
| Launch Files | 3,415.67 | 3,346.41 | -2.03% |
| Both launches | 6,037.99 | 5,915.60 | -2.03% |
| Files End/Home twice | 514.20 | 506.30 | -1.54% |
| Six window changes | 1,293.96 | 1,298.07 | +0.32% |
| All 12 desktop actions | 7,846.15 | 7,719.97 | -1.61% |

The two BLOCK devices in `bsp/spectre-mpu/handoff.json` each call
`sd_init`. Both still verify the whole pack. The two scan times include
SPI reads, index capture and CRC validation. They exclude card startup,
the RAM loader and other boot work. A future shared mount could save
another scan if it preserves validation after card changes and failed mounts.

The desktop figures sum input-to-presentation counters for the first
matching scene after each action in HDL's `tests/spectre-mpu/desktop-ipc.sh`.
They exclude scripted delays, cursor-only frames and repeated frames.
The script opens Clock and Files, navigates Files, raises, moves and resizes
Clock, then raises, moves and restores Files. All four runs reached geometry
63, restored the expected headers and reported zero scan misses over UART.
Two runs per version give limited evidence for small differences in individual
window operations. No visual inspection or timing closure test was performed.

## In-memory comparison on the same FPGA

Read the 5,237 sectors into SDRAM once and time with `mcycle` at 72,000
cycles/ms. Two passes used the same buffers and reversed decoder order.
Both CRC implementations checked the entire 2,681,344 bytes against
`43fc9590`. Both decoders produced identical bytes for every occupied
page on both passes (rolling hash `c60054c9`). Empty index entries are skipped.

| Work | Before (ms) | After (ms) | Time change |
|---|---:|---:|---:|
| CRC32, nibble vs byte table | 2,041.43 | 999.27 | -51.05% |
| 1,113 LZ4 pages | 1,728.58 | 1,626.09 | -5.93% |
| All 1,187 occupied pages including 74 raw | 1,757.19 | 1,654.75 | -5.83% |

The old eight 512-byte copies per page alone took 448.98 ms
over the 1,187 pages. Direct reads avoid that step. This is a separate
copy-loop measurement, not an additive prediction of application latency.
The microbenchmark excludes SD transfer and desktop work. The pack format,
compression ratio, encoder and SPI clock (6 MHz) are unchanged.

## Build and validation

* QOS storage baseline `d09eb21d`. Both timed builds used identical
  retained-test assembly, board device definitions and runtime inputs
  from the existing slot 4 setup (QOS harness `a5fe9d4d`, FP-RISC
  `d6419f04`). Only the storage sources differed. Temporary cycle reads
  bracketed the sector loop in each build. The stock retained-test build
  was also compiled separately without the hooks.
* Same FPGA image SHA-256
  `cece95599db9074406450f1886dadc047a034c7ea153944a1d53de380f069a66`.
  SRAM loads left flash and the installed application pack in place.
* The linked test desktop drops 4,096 B of BSS by discarding the
  sector-only cache. Text plus data grows 1,184 B. The aligned arena
  grows from 2,097,152 to 2,101,248 B. Sector users keep their cache.
* Desktop verification uses a 256-entry table. ROM retains the smaller
  table. The decoder copies forward in aligned words for matches of
  at least 12 bytes with a multiple-of-four distance. It handles other
  matches and tails bytewise. Journal reads keep the raw sector mapping.
* Host checks passed with AddressSanitizer and UndefinedBehaviorSanitizer.
  Run `cc -std=c11 -O2 tests/mpu-pages.c -o /tmp/mpu-pages && /tmp/mpu-pages`
  for the self-contained regression. With a matched pack and volume,
  compile `tests/mpupack.c` and pass `handoff.pack handoff.img` to compare
  the direct and sector paths over all 1,536 pages. The source volume's
  first sector uses the existing special header checks.
* Installation and interruption tests passed for the default slot and
  slot 4. RV32 compile checks covered plain, paged and packed profiles.
