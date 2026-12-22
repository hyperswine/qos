# Making the Spectre-MPU desktop respond

Kind: measurement. Follows the
[responsiveness trial](2026-12-22-SPECTRE-MPU-RESPONSIVENESS.md), where each
input event took about 11 seconds. Same board, script, card and 54 MHz clock.

## Result on the Tang Nano 20K

Input to completed flip, in milliseconds, with Clock and a 24-row Files open
unless noted. All three runs are from 22 December 2026.

| Step | Before | Cache only | Cache and software |
| --- | ---: | ---: | ---: |
| Hover a shortcut, no windows | 1,794 | 751 | 321 |
| Hover, Clock open | 5,093 | 2,120 | 548 |
| Drag a window one step | 10,983 | 4,501 | 773 |
| Files, End key | 11,150 | 4,542 | 787 |
| Files, Home key | 11,032 | 4,487 | 749 |
| First launch of Clock | 22,940 | 8,935 | 6,546 |
| First launch of Files | 32,484 | 12,696 | 8,325 |

No run reported a scan miss. Frames without the running clock have the same
signatures in all three. Peak buddy use rose from 1,662,976 to 1,728,512 of
2,187,264 bytes. Logs: [before](spectre-mpu/speed-before-uart.txt),
[cache](spectre-mpu/speed-cache-uart.txt),
[after](spectre-mpu/speed-after-uart.txt).

Terra II was launched from the retained build, shown at three detail levels,
saved and closed, and both windows came back. Its longest warm render took
54 ms. The panel was not looked at.

## Where the time went

Painting was 2% of an event and the GPU 0.1%. A QEMU plugin that counted
instructions by function put about 70% in the kernel, copying cells.

* **scene2d copied the scene at every node.** `measure` and `node` walked the
  tree with Sys.loop, which copies its whole state after each step. The state
  held the rest of the tree and every entity so far. The module now sizes
  each node once, bottom up, and places from those sizes with plain
  recursion that the compiler proves total. For the two-window desktop on
  macOS arm64 this took layout from 19.8 to 0.96 million instructions. Old
  and new gave identical entities for 3,000 generated trees.
  `tests/scene2dlayout.fpr` keeps a digest from the old module.
* **memcpy moved bytes.** The RV32 runtime copied each cell a byte at a time,
  about 140 instructions for a small one. That fix, a cheaper empty-bucket
  test and a cheaper image test are in fprisc.
* **The processor had no cache.** Each instruction took at least one SDRAM
  transaction. HDL now has an 8 KiB cache in front of SDRAM.
* **Pointer moves queued up.** The surface driver now answers only the last
  of a run of moves, so a drag does not fall further behind.

Prefer recursion or a fold to Sys.loop for walking data. Sys.loop is for
long-lived loops, where copying a small state is what frees the garbage.

## Tried and left out

* Keeping each unchanged window's entities between frames. With layout this
  cheap it saved about 3% of instructions over the test script and raised
  peak memory by 53 KiB.
* Replacing the shell's Sys.loop with recursion and an occasional tidy. It
  copied more, not less.
* A lookup table for glyph widths. No gain.
* Moving kernel code to the 16 KiB fast RAM. In the simulated cache model
  even a 32 KiB cache gains only 2.4% over 8 KiB, so few misses are left for
  it to remove.

## What is left

An event still takes about 0.75 s, against a 33 ms target for dragging. The
remaining 4 million instructions are spread over allocation, messages, layout
and decoding with no single large part. The likely next steps are sending
only changed windows to the graphics service and a shorter allocation path
for process images. A first launch is mostly reading and verifying the image.

## Card slots

`HANDOFF_SLOT` picks which installed app pack a kernel and installer use.
Slot 0 is the first pack and has not moved. Slots 1 to 5 lie directly behind
the old reservation, 6,656 sectors each, with markers at LBA 120979458 + slot.
A slot is written once and only over erased sectors. On the development card
slot 1 holds the apps measured here, CRC32 330fbd3e, 5,111 sectors.

```sh
export DESKTOP_CRC32=330fbd3e HANDOFF_SLOT=1 QOS_PROCESS_HANDLES=1 SPECTRE_MHZ=54
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT" retained
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$OUT/ram.bin" \
  "$OUT/system/fs.bin" --sram "$FABRIC" --until 'Spectre windows ready'
```
