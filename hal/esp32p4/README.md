# ESP32-P4: QOS riscv32 on bare metal, with Wi-Fi (no ESP-IDF)

The P4 has no radio. On the Function EV board an ESP32-C6 running Espressif's
ESP-Hosted firmware sits on the P4's SDMMC controller. These files drive it
from bare metal and put a small IPv4 host on top. On that, the QOS server
kernel (`hal/os`, the same one the Spectre-SPU runs) serves an FP-RISC
program such as Logbook or Inventory from the 32 MiB PSRAM.

| File | What it is |
|---|---|
| `start.S`, `trap.c`, `board.c`, `p4.h`, `ram.ld` | a RAM-loaded image: UART0 console, SYSTIMER clock, trap report |
| `hosted.c/.h` | SDMMC controller, SDIO card set-up, ESP-Hosted frames both ways |
| `wifi.c/.h` | ESP-Hosted RPC (protobuf written by hand): station join |
| `../net/net.c/.h` | ARP, ping, DHCP client, TCP server behind `hal/os/osnet.h` |
| `clock.c` | the analog control bus, the core supply and the 360 MHz CPU clock |
| `psram.c/.h` | the in-package 32 MiB PSRAM: supply, clock, mode registers, cache, mapping at 0x48000000 |
| `loader.c` | first stage: starts the clock and the PSRAM, takes a kernel over the console, checks it, jumps |
| `kernel.c`, `kernel.ld` | the board under the QOS server kernel: console, time, random seed, join, network polling |
| `../../tools/build-esp32p4.sol` | builds `loader.bin` and `kernel.bin` for one program |
| `wifi_test.c`, `net_test.c`, `psram_test.c` | board checks |
| `../../tests/net.c` | host test of the stack against a scripted peer |

## Measured on the board (30 December 2026)

- Join (WPA2, credentials compiled in from the owner's `wifi.env`, sent to
  the C6's RAM only, never printed): configured in 1.9 s, joined in 4.9 s.
- DHCP lease 3.1 s after start. Ping 10/10, 4-39 ms.
- HTTP, 200,000 bytes, every byte checked, three runs: 0.66-0.67 s each
  (about 300 KiB/s), no resends, no link errors.
- At the 400 kHz the link starts at, the same transfer took 6.2 s.

## QOS on the board (30 December 2026)

```sh
FPRISC_ROOT=... P4_WIFI_ENV=/path/to/wifi.env fpr sol tools/build-esp32p4.sol NEW_DIR \
    /path/to/logbook/src/logbook.fpr "--port=6700 --address=0.0.0.0 --store=data/logbook.kvlog" [SEED_DIR]
cc -O2 -Ihal/link -o qhost tools/qhost/qhost.c hal/link/qlink.c -lm
qhost p4load /dev/cu.usbmodem... NEW_DIR/loader.bin NEW_DIR/kernel.bin [--until TEXT] [--seconds S]
```

`qhost p4load` has `esptool.py` put the loader in RAM through the ROM
downloader, sends the kernel to it over the same UART (2 MiB takes 22 s at
921,600 baud), then shows the console until interrupted. On every way out
it resets the board, which then boots what its flash holds. The wire
between the two is in `loader.c`'s header.

| | Logbook page (91,857 bytes) | Inventory page (148,349 bytes) |
|---|---|---|
| P4, 360 MHz, Wi-Fi | first byte 0.44-0.45 s, whole 0.59-0.60 s | first byte 0.85-0.86 s, whole 1.17-1.23 s |
| P4, 40 MHz (the ROM's clock), Wi-Fi | first byte 2.1-2.2 s, whole 2.4-2.6 s | not measured |
| Spectre-SPU, 54 MHz, UART at 1 Mbaud | first byte 2.4 s, whole 4.0 s | runs out of its 8 MiB |

Each row is three or four fetches of the first page from a Mac on the same
network; the pages were the same bytes each time, and Inventory's is the
size the host build serves. Heap after start: 30.6 MiB (Logbook), 30.1 MiB
(Inventory). PSRAM check (`psram_test.c`, all 32 MiB written and read back
at 360 MHz): 1.8 s to write, 1.1 s to read, no wrong word.

## Settings and limits

- The SDIO link runs one data line at 20 MHz. Four lines read correctly
  but every write fails its CRC status, at 400 kHz too. Not understood yet.
- `REQ_GET_MAC` takes the interface (0 = station), not the Wi-Fi mode.
  Asking with 1 returns the access point's address, and a network drops
  every frame sent from it: the join works and nothing else does.
- The C6's modem sleep is turned off (a server answers at once).
- `net_test.c`'s random numbers (TCP sequence numbers, DHCP ids) come from
  the timer and are guessable. The kernel seeds its generator from the
  chip's random number register (16 words, 60 us apart) and stirs in frame
  arrival times. The SAR ADC noise source ESP-IDF turns on for that
  register is not turned on here, so the seed is weaker than ESP-IDF's.
- Images are RAM-loaded: the ROM downloader takes at most the 64 KiB at
  0x4ff10000 (tests, the loader), the loader puts the kernel in PSRAM.
  Nothing is written to flash, and a reset returns the board to what its
  flash holds.
- The core supply must be raised before the fast clock. The ROM runs the
  core from the internal regulator (about 1.15 V). At 360 MHz on that,
  PSRAM accesses that came spaced apart returned bus errors and wrong
  bytes, while a tight memory test passed. `p4_cpu_fast` does what
  ESP-IDF does first: DC-DC converter at setting 27 (about 1.25 V),
  internal regulator off.
- The second-level cache is set to 256 KiB. At 512 KiB the memory test
  read wrong words from word 0x2000 on (chip revision 1.x); 128 KiB and
  256 KiB pass.
- After code is written into PSRAM: write the data cache back and
  invalidate the instruction caches through the ROM (`psram_code_written`).
  `fence.i` alone left stale instructions.
- The PSRAM bus runs at 20 MHz (ESP-IDF's slowest setting; its 200 MHz
  needs the timing tuning, not ported). The caches hide most of it.
- The console UART's receive count is in the UART's own 40 MHz clock
  domain: at 360 MHz, read the count once and take that many bytes
  (`p4_read`), or bytes are read that were never there.
- The kernel polls: no interrupts, no timer wake-up. An idle board spins.
- There is no time source, so the wall clock starts at 0.

## Not done

- Booting from flash (it would overwrite what the board's flash holds).
- PSRAM at 200 MHz, the ADC noise source, SNTP, four-line SDIO writes.
- IPv6, outgoing connections, DNS, out-of-order reassembly.
