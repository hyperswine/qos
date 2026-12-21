# Automatic window paging on the Tang Nano

The [first SD trial](2026-12-22-SPECTRE-MPU-DESKTOP-STORAGE.md)
installed a read-only copy of the original application set. The second
slot contains the same HUD and application logic with the checkpoint
adapter. The kernel starts Main and two gateway actors. Clock and Files
are loaded on first use. Main keeps the gateway addresses even when
their client processes are gone.

## Policy and state

* A window that loses focus completes its Focus False update first.
  Below 1,572,864 free bytes the gateway tries to release the unfocused
  process. This reserves a 1 MiB image plus 512 KiB of initial runtime
  space. It is a policy threshold, with no guarantee of contiguous space.
* A checkpoint is the real app model, encoded with its FP-RISC record
  codec and std/wire Fast. Its limit is 16 KiB. The kernel appends it
  through Files, verifies an exact readback, then kills the client PID,
  waits for the image count to fall, revokes grants and retires the
  actor records. The app does not have a write grant to the paging log.
* The gateway retains the dimensions, revision, length and QLog payload
  hash. On the next delivery it reads and checks the bytes, loads the
  matching installed archive under a new PID, reapplies the grant and
  budget, and restores the model before delivering input. A restore
  failure keeps the page reference. A failed save keeps the live app.
  Ordinary events use typedactor.passOn so the client replies directly.
* Closing the window drops the reference. The current implementation
  keeps its index only for the running desktop. Checkpoint records may
  persist on the card. They do not provide reboot recovery, encryption or
  a general-purpose virtual memory system. The apps share machine memory.
  A stored model does not serialize actor mailboxes, code or I/O handles.
* The checks cover the named desktop applications with the companion
  schemas in tests/mpupages. A new app needs an appropriate codec.
  The pressure check runs at focus loss. A background allocation that
  cannot wait for a focus change can still exhaust a process budget.

## Physical layout at the time of the paging trial

The [game handoff trial](2026-12-22-SPECTRE-MPU-HANDOFF.md) subsequently
used the first free marker and part of the game extent. Both desktop
slots remain unchanged.

The one-time second installer checked the capacity and MBR, the first
marker, every byte of the first slot against its CRC, and every remaining
sector for FF before writing. The application slots have independent
markers. The second marker was committed last, after all data and the
empty paging superblock had been read back. All writes stayed within
the owner-approved reservation.

| Use | First LBA | Last LBA inclusive |
| --- | ---: | ---: |
| Slot A marker | 120979456 | 120979456 |
| Slot B marker | 120979457 | 120979457 |
| Unused header sectors | 120979458 | 120979463 |
| A, original desktop | 120979464 | 120983559 |
| B, paging desktop | 120983560 | 120987655 |
| Unused space for game image | 120987656 | 120994311 |
| Kernel checkpoint QLog | 120994312 | 120995847 |

The paging kernel presents slot B as a 512-page read-only device and
the last 192 pages as a second block device. Both the sector mapper and
the low-level SD write routine reject writes outside that last extent.
Applications can access permitted files only through the namespace.
The MBR does not advertise this reservation. Repartitioning the card or
extending the FAT partition could destroy it. The driver rejects a
changed map. Checksums detect accidental corruption on trusted media.

## Reproduction

Use the [window trial](2026-12-22-SPECTRE-MPU-WINDOWS.md) environment,
palette and staged SDK. Start with separate working copies of the two
application projects. Copy tests/mpupages/clockpage.fpr and filespage.fpr
beside the respective src/clock.fpr and src/files.fpr. Build each with
QOS_RV32_WINDOWED=paged and the normal riscv32-qos tangnano20k flags.
Build the spectre/windows Main entry as before. Matching versions of
Main, the SDK and kernel are required for the message protocol.

| Image | Archive bytes | Resident before placement | Dynamic budget |
| --- | ---: | ---: | ---: |
| Main | 906124 | 947520 | 786432 |
| Clock | 452316 | 500864 | 393216 |
| Files | 549994 | 595264 | 524288 |

For a fresh virt32 fixture, seed the same three applications and three
records as the window trial into a 4 MiB disk. The tested seed had a
head of 480 pages. Use the SD profile link script and flags from the
window trial with the following changes.

* Set SYSTEM to bsp/spectre-mpu/paged.fpr and add -DMPU_PAGED to
  NATIVE_CFLAGS_EXTRA. Keep -DMPU_WINDOWS and the other window flags.
* Use QEMU with -m 8M and -snapshot. The virtual test uses one writable
  snapshot for both services. The physical build separates them.
* Expect the Files eviction, restoration and final hud pass. Rebuild
  with -DMPU_PAGE_STRESS for the extra allocation and the Clock test.
* For the failure test set SYSTEM to tests/mpupagefail.fpr with the same
  test C source. Expect page failure recovery HOLDS.

To run the already installed card on an idle board use a fresh OUT.
The kernel and SRAM are volatile. This profile writes checkpoints
only to the reserved log. Use the window trial qhost interaction,
allowing 145 seconds for each expected result on a cold launch.

```sh
export DESKTOP_CRC32=2aecb05e SPECTRE_MHZ=54 QOS_PROCESS_HANDLES=1
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT" paged-test
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$OUT/ram.bin" \
  "$OUT/system/fs.bin" --sram "$fabric/scene.fs" --until 'Spectre windows ready'
```

The card slot is a 2 MiB buffered v2 image. The seeded records occupy
pages 1 through 479. The immutable slot sets d504 and s504, leaving
eight unused pages beyond the data area. The installed image SHA-256 is
`cb2f62f2af7a96b01f2c5e808f36d1882e15d6f000c0f8a03df5a3e2acbe0a8e`.
Do not run either installer on an already provisioned card.

## QEMU results

[Selected virt32 output](spectre-mpu/paging-virt32.txt) separates
three runs on disposable snapshot disks. The input and GPU descriptor
checks are the same as the window trial. All scan counters in virt32
are stubs.

* Ordinary run with the exact 2 MiB slot B image. Files left memory
  under PID 3 with 1,433,600 bytes free and returned under PID 4.
  The save and retirement released 1,036,288 net bytes. The 285-byte
  checkpoint restored revision 5. The script completed 19 presentations.
* Stress run with the 4 MiB seed. An extra 1,114,112 bytes in temporary
  64 KiB blocks put Clock under pressure after its second lap. The test
  removed those blocks after Clock was evicted. Clock returned under
  PID 5 from a 209-byte checkpoint at revision 9. The observer required
  lap 1, lap 2 and a newly recorded lap 3 in the same model. It also
  required both app evictions and restorations. The test first checked
  idle redraws with Clock focused and saw its normal tick. The passing
  script returns focus to Files before the five idle polls.
* Failure run. A storage actor refused an append as disk full. The
  original process and exact model survived. After a successful save
  the test wrote a same-length record with its first byte changed.
  The gateway refused it before launching an image. Restoring the
  correct record allowed a fresh process to load the same model. The
  image count returned to zero on shutdown.

## Physical results

The [Tang Nano UART trace](spectre-mpu/paging-uart.txt) begins with
the second installer's successful readback (transfer CRC32 421bdfe5).
A separate volatile load of the 1,068,588-byte kernel (638ad3b3) sent
no applications. The board verified slot B and mounted the page log.
The tested kernel SHA-256 was
`31e442f989ffb6c52718ccfe5d9311c5b196b30ae386b2c1added92dc503c26f`.
The supervisor shutdown cleanup and extraction of the pressure
threshold into a test parameter followed this board build. The later
source passed the ordinary QEMU test.

Clock and Files loaded on demand. After the first lap, directory
selection and Readme preview, raising Clock triggered real pressure
without the QEMU test allocations. The board evicted Files under
PID 3. Free memory rose from 1,097,728 to 2,129,920 bytes, a net gain
of 1,032,192 bytes. The desktop retained the previous window view.
Clock moved, resized and recorded a second lap. Refocusing Files loaded
PID 4 and restored the 285-byte revision 7 model. The restored preview
matched signature ecfb7802. Backspace returned to the directory and
produced 403727a2. Both laps were present. The live and geometry masks
reached 127 and 63. All eight comparable signatures matched virt32.
No independent visual check of the panel was made.

Peak measured usage was 4,231,168 of 4,993,024 allocator bytes. All 22
reports had zero scan misses. The presentation before Files was
restored was at scan 15,347 and the next at 17,019. At 59.36 scans
per second that interval was about 28.2 seconds. It includes input,
loading, restoration and drawing. This is too slow for interactive
use. No physical pressure was injected to force Clock out as well.

### Repack the offline seed

The following check reproduces the compact immutable slot from a fresh
4 MiB seed. The input must be the untouched mkdisk result with zero-filled
unused space. Supply a new output path. This reads and writes regular
files in the test workspace only.

```sh
python3 - "$OUT/paged.img" "$OUT/bank-b.img" <<'PY'
import pathlib, re, sys, zlib
src = pathlib.Path(sys.argv[1])
assert src.is_file()
v = src.read_bytes()
h = re.fullmatch(rb'QLOG ([0-9]+) v2 w0 c1 d896 s896 m0\n', v[:4096].rstrip(b'\0'))
assert h and len(v) == 4194304 and 1 < int(h[1]) <= 504
assert not any(v[int(h[1])*4096:])
b = (b'QLOG '+h[1]+b' v2 w0 c1 d504 s504 m0\n').ljust(4096,b'\0') + v[4096:2097152]
with open(sys.argv[2], 'xb') as out:
    out.write(b)
print('%08x' % zlib.crc32(b))
PY
```

The CRC is specific to the installed archives. Do not substitute a new
build's CRC for the pinned value when mounting an older card. The
standalone installer source is install_desktop.c. The second slot
uses MPU_PAGE_INSTALL and DESKTOP_IMAGE_CRC=0x2aecb05e. Its SHA-256
was `b7bd94528be8a86c63983360fd38ed8d98519fba31420c6c1cfc8eebab1ba64d`.
The RAM loader received that program and the immutable volume in one
transfer. Normal kernel builds link no installer.
