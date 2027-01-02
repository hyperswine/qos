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
| `../net/mdns.inc` | the board's name on the local network: `NAME.local` and an `_http._tcp` service (mDNS, DNS-SD) |
| `unpack.h` | the LZ4 block reader the flash loader expands the kernel with |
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
| P4, 360 MHz, PSRAM at 200 MHz, Wi-Fi | first byte 0.26-0.27 s, whole 0.32-0.34 s | first byte 0.47-0.49 s, whole 0.58-0.59 s |
| the same, PSRAM at 20 MHz, 5,840-byte send buffer, no watcher | first byte 0.44-0.45 s, whole 0.59-0.60 s | first byte 0.85-0.86 s, whole 1.17-1.23 s |
| P4, 40 MHz (the ROM's clock), Wi-Fi | first byte 2.1-2.2 s, whole 2.4-2.6 s | not measured |
| Spectre-SPU, 54 MHz, UART at 1 Mbaud | first byte 2.4 s, whole 4.0 s | runs out of its 8 MiB |

Each row is three or four fetches of the first page from a Mac on the same
network; the pages were the same bytes each time, and Inventory's is the
size the host build serves. Heap after start: 30.6 MiB (Logbook), 30.1 MiB
(Inventory). PSRAM check (`psram_test.c`, all 32 MiB written and read back
at 360 MHz): 1.8 s to write, 1.1 s to read at 20 MHz; 0.40 s and 0.45 s
at 200 MHz; no wrong word at either.

The first row is this tree (both pages measured again after the changes
were brought onto main: Inventory first byte 0.47-0.48 s, whole 0.57-0.58 s,
the same bytes). What made the
difference, in the order of its size: the PSRAM bus speed (the page is
built in PSRAM), the send buffer (below), and the descriptor watcher, which
took about 5 ms off the first byte. 48 fetches, 8 at a time, all returned
the whole page.

## Settings and limits

- The SDIO link runs one data line at 20 MHz. Four lines work with
  `SERVER_CFLAGS=-DHOSTED_LINES=4`: every four-line write used to fail
  its CRC status because commands did not set the controller's hold
  register (CMD bit 29), so outgoing bits changed on the edge the C6
  samples. On 2 January 2027 a four-line build joined and served 124
  Logbook pages, with page times no different from one line (the link is
  not what limits a page), so one line remains the default.
- `REQ_GET_MAC` takes the interface (0 = station), not the Wi-Fi mode.
  Asking with 1 returns the access point's address, and a network drops
  every frame sent from it: the join works and nothing else does.
- The C6's modem sleep is turned off (a server answers at once).
- `net_test.c`'s random numbers (TCP sequence numbers, DHCP ids) come from
  the timer and are guessable. The kernel seeds its generator from the
  chip's random number register (16 words, 60 us apart) and stirs in frame
  arrival times. On revision 1.x, `entropy.c` enables the ADC1 noise
  source during collection and checks conversion completion and adjacent
  repeated words. Startup stops on failure. These checks do not measure
  entropy or certify the source.
- In the default RAM build, the ROM downloader takes at most the 64 KiB at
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
- The PSRAM bus runs at 200 MHz (`-DPSRAM_BUS_DIVIDER=2`, the default;
  4 is 100 MHz, 8 is 50 MHz, 20 is 20 MHz). Below divider 6 `psram.c` does
  what ESP-IDF's `mspi_timing_by_dqs.c` does at every start: writes a
  pattern at 20 MHz, reads it at speed with each of the four strobe phases
  and each of the 31 pad-delay settings, and takes the middle of the
  longest run that reads right. It prints what it found ("strobe phases
  that read right ++++", "pad delays ... taking 17 of a run of 22") and
  stops when no phase works or fewer than two delays in a row do. On this
  board the result was the same at every start. Only the RAM-loaded path
  was run with it; the flash-boot path calls the same `psram_start` but
  was not run.
- Each connection keeps `P4_NET_TX_BUFFER` bytes (default 128 KiB) of
  what its peer has not acknowledged. A page larger than the buffer goes
  out a bufferful a round trip, and a round trip over this Wi-Fi is 4 ms
  or more: with the stack's own 5,840 bytes the Logbook page took
  0.39-0.42 s, with 32 KiB or more 0.32-0.33 s.
- The descriptor watcher (`-DOS_WATCHER`, hal/os/os.c): `Os.watchOpen`
  and its family work here, in both the plain and the directional
  (`watchArmEvents`) forms. Nothing interrupts; the scheduler asks
  `hal_irq_claim` on every pass and a watcher with a ready descriptor
  answers as a device would. A watcher's time limit was not exercised on
  the board.
- A chip whose revision is outside 0.1 to 2.x is refused before any ROM
  address is called (`p4_revision_known`).
- A frame stream from the C6 that loses its place fails the link, which
  is then started again, instead of reading on. A join the C6 says
  nothing about for a minute restarts the link too.
- The console UART's receive count is in the UART's own 40 MHz clock
  domain: at 360 MHz, read the count once and take that many bytes
  (`p4_read`), or bytes are read that were never there.
- The kernel polls: no interrupts, no timer wake-up. An idle board spins.
- Until SNTP succeeds, Os.wallClock returns uptime in seconds. Set
  `-DP4_SNTP_SERVER=0xa29fc801u` for 162.159.200.1 or substitute your own
  numeric IPv4 time server. No peer is configured by default. The client
  uses UDP port 123, retries after timeout and refreshes hourly. Time is
  unauthenticated and can jump. Keep deadlines on the monotonic clock.

## Not done

- Removable SD storage.
- IPv6, outgoing connections, DNS lookups, out-of-order reassembly.

## Logbook from flash, found by name (1 January 2027)

The board boots QOS from its flash, starts Logbook and answers to
`logbook.local`. Nothing has to be loaded over the UART and nobody has to
read the address off the console.

```sh
umask 077
P4_MDNS_NAME=logbook P4_MDNS_PORT=6700 \
SERVER_CFLAGS="-DP4_PERSIST -DP4_SNTP_SERVER=0xa29fc801u" \
  fpr sol tools/build-esp32p4.sol "$OUT" /path/to/logbook/src/logbook.fpr \
    "--port=6700 --address=0.0.0.0 --store=data/logbook.kvlog"
fpr sol tools/p4-flash.sol "$OUT" "$BACKUP/original.bin"
esp --after no_reset write_flash 0xd10000 "$OUT/flash.bin" &&
esp verify_flash 0xd10000 "$OUT/flash.bin"
```

This is the application slot alone; the table and the selector are the
ones "Standalone server" below installs, and must be in place first (read
0x8000 and 0xee0000 back and compare them with `qos-table.bin` and
`selector.bin`). From another machine on the network:

```sh
dns-sd -B _http._tcp local        # macOS; avahi-browse -r _http._tcp on Linux
open http://logbook.local:6700/
```

What was added for it:

- **The name** (`../net/mdns.inc`, `P4_MDNS_NAME`, `P4_MDNS_PORT`). The
  board announces itself twice when DHCP binds, joins the mDNS group
  (IGMPv2) and answers questions for its address, its service and the
  list of service types, by multicast or to the asker alone as asked. It
  does not probe for a name already in use, so pick one nothing else has.
  The file's header lists the rest of what is left out.
- **A packed kernel.** Logbook's kernel is 2,076,080 bytes and the slot
  holds 1,900,544 with the loader. `tools/p4-layout.c` packs the kernel
  as one LZ4 block (786,174 bytes), expands it again with the loader's
  own `unpack.h` and compares before saving; `flash.c` expands it into
  the PSRAM and checks the size and the CRC of the result as before. The
  image is 851,792 bytes.
- **Writeback** (`P4_WRITEBACK_MS`, default 5 s, `../os/ramfs.c`).
  Logbook's entries are appended to files `std/store` keeps open and
  never syncs. Those reached the flash only on a sync or a close, so an
  entry added from a browser was gone after a reset. A change nobody
  synced is now saved once it has waited that long. A reset inside the
  wait still loses it.

Measured on the board (Function EV, revision 1.3, same network as a Mac):

| | |
|---|---|
| Reset to "ready 6700" | 3.05 s |
| Reset to an address, SNTP and the first announcement | 6.1 s, three resets |
| `dns-sd -B _http._tcp` | lists `logbook` |
| `dns-sd -L logbook _http._tcp` | `logbook.local.:6700`, `path=/` |
| `logbook.local` looked up by `curl` | 5 ms |
| First page by name (91,857 bytes), three fetches | 0.32-0.33 s |
| Entry added in a browser, two resets 8 s later | there after both |

Not tried: a second machine with the same name, a Linux or Windows
resolver, a network that filters multicast, a lease renewal with the name
in use, a power cut (the resets used the serial adapter's line), and the
writeback's failure message. Entries show UTC: the board has no time
zone. The store is the 512 KiB snapshot described under "Persistence
semantics", written whole on every save.

## Standalone server on the Function EV, P4 revision 1.3

The optional flash build uses the existing second-stage bootloader. The
loader in internal SRAM checks the partition map, initializes PSRAM, expands
the mapped, packed kernel into it and checks its size and CRC before jumping. The kernel runs from
PSRAM. SPI operations switch to an internal stack and use a 256-byte SRAM
buffer while external caches are suspended. ROM entry points and the
application descriptor follow FP-RISC's ESP32-P4 bare-metal flash bench.

Only use the layout below on the qualified 32 MiB board with secure boot
and flash encryption disabled. **The binary, private build directory and
installed image contain the Wi-Fi credentials in cleartext.** Protect the
backup too. Keep these files out of the repository.

From the repository root with FPRISC_ROOT and P4_WIFI_ENV set, OUT an
unused absolute path and BACKUP a private directory, use esptool.py 4.14
with the following steps. Install pkg-config, OpenSSL development headers and zlib first. Keep stable power during programming.

```sh
umask 077
esp() { esptool.py --chip esp32p4 --port "$PORT" --baud 921600 "$@"; }
esp read_flash 0 0x2000000 "$BACKUP/original.bin"
esp verify_flash 0 "$BACKUP/original.bin"
shasum -a 256 "$BACKUP/original.bin" > "$BACKUP/original.sha256"

SERVER_CFLAGS="-DP4_PERSIST -DP4_SNTP_SERVER=0xa29fc801u" \
  fpr sol tools/build-esp32p4.sol "$OUT" "$PWD/tests/p4-server.fpr" "--port=6700 --address=0.0.0.0"
fpr sol tools/p4-flash.sol "$OUT" "$BACKUP/original.bin"
```

Stop on any failure. The layout tool requires the original factory table,
erased target space and a P4 image with a valid SHA-256 digest. It writes
local files only. The original nvs, phy_init, factory and storage partitions
remain in place. Install and verify the application and OTA selection
before publishing the new table.

```sh
esp --after no_reset write_flash 0xd10000 "$OUT/flash.bin" 0xee0000 "$OUT/selector.bin" &&
esp --after no_reset verify_flash 0xd10000 "$OUT/flash.bin" 0xee0000 "$OUT/selector.bin" &&
esp --after no_reset write_flash 0x8000 "$OUT/qos-table.bin" &&
esp verify_flash 0x8000 "$OUT/qos-table.bin"
```

A hardware reset now boots the test app. It checks a 32-byte read from
`/dev/urandom`, appends one byte to boot.log and serves the count and
wall clock on TCP 6700. Check the count before and after reset. To select
the original firmware again, restore and verify the backed-up 4096-byte
table at 0x8000 (also emitted as factory-table.bin). That leaves the QOS
credentials and files in flash. Restoring the entire verified backup
also removes them and discards any changes made since the backup.

### Persistence semantics

The 1 MiB partition at 0xf00000 holds two 512 KiB snapshots, including
paths and metadata. Successful whole-file writes, append, rename,
mkdir, remove, and sync or close of a changed writable file checkpoint
the whole tree, including other open files. A change that none of these
covers (bytes written to a file that stays open) is checkpointed once it
has waited `P4_WRITEBACK_MS` (5 s). First mount uses seed files
only when there is no committed snapshot. Each save erases the necessary
sectors of the alternate bank and verifies the bytes before publishing
a marker. Mount picks the newest CRC-valid generation. A failed save
can leave RAM ahead of flash. Treat errors as failures and restart after
an I/O fault. This is for small infrequent writes. There is no wear
levelling, file encryption or multi-call transaction isolation.

Host checks are in tests/p4-{store,time,entropy}.c and tests/p4-layout.c.

### Hardware check, 30 December 2026

On one Function EV rev 1.3, the complete 32 MiB backup matched the device
digest before installation. Data beyond the factory storage partition
occupied 0xc10000 through 0xd0ffff, so the OTA slot starts at 0xd10000
and has 0x1d0000 bytes available including loader and padding. The
303,456-byte application, selector and table passed flash verification.

| Hardware reset | Seconds to SNTP | Persisted boot count | HTTP 200 checks |
|---|---:|---:|---:|
| First | 5.44 | 1 | 5 |
| Second | 7.48 | 2 | 10 |
| Third | 5.40 | 3 | 10 |

Each reset entered QOS from flash in about 0.30 s, passed the ADC startup
check and served the test application after Wi-Fi joined. The final UTC
sample on each run agreed with the host to the displayed second. Resets
used the serial adapter's reset line with power connected. Write
interruptions were simulated on the host at 44 I/O boundaries. No
physical power-cut, endurance or removable-card tests were performed.

With the PSRAM at 200 MHz (later the same day, same board): the image built
from this tree was written to the same slot and verified, and three hardware
resets each ran the strobe tuning from flash (22 delay settings read right,
the middle one taken, as when loaded over the UART), passed the ADC check,
joined and served; the persisted boot count went 4, 5, 6 and the clock
agreed with the host to the second. The table and selector already in flash
were the same bytes and were not rewritten.

## Experimental dedicated network core (RAM only)

The default remains one core. On Function EV chip revision 1.3, set
`P4_NETWORK=worker` to run Wi-Fi and TCP on physical core 1. Core 0 still
runs all actors, the watcher and the filesystem. This is one FP-RISC hart.
The second core uses a 32 KiB PSRAM stack and a private pool of 20 full
TCP buffers and 64 small allocations. At the default TX size this costs
about 2.66 MiB of application heap. The build rejects P4_PERSIST with
this mode. Do not package the experiment for flash.

While the worker joins the network again after an outage it keeps
answering core 0 from inside its waits on the C6, so actors keep running;
frames are refused as busy until the link is back and TCP sends them
again. This path has been built but not yet run on the board.

From the repo root with FPRISC_ROOT and P4_WIFI_ENV set, choose a new
private OUT directory per build. Use the RAM loader above and keep the
serial monitor open during measurements. For Inventory use the last
command line argument shown below so a fresh RAM filesystem needs no
pre-existing data directory.

```sh
umask 077
export P4_NETWORK=worker P4_ACCEPT_LIMIT=3 SERVER_CFLAGS=-DP4_STATS
fpr sol tools/build-esp32p4.sol "$OUT" ../inventory/src/inventory.fpr \
    "--port=6700 --address=0.0.0.0 --store=inventory.log"
# After qhost p4load reports the board address, in a second terminal
fpr sol tools/p4-bench.sol "http://$IP:6700/" 148349
```

For Logbook use ../logbook/src/logbook.fpr, omit --store and expect
91857 bytes with the tested revision and empty store. Match the byte
count to a known-good page if changing the app. Repeat with
`P4_NETWORK=single` to isolate worker cost. P4_ACCEPT_LIMIT applies per
listener to accepted connections until application close. It is optional
and can delay a new client behind long-lived sessions. It does not cap
all half-open or established TCP connections.

### Refusing pages before memory runs out

A live page costs the program far more memory than its connection costs
the stack: an open Logbook page held 3 to 4.5 MiB of the 30 MiB heap, more
as the log grew, and drawing a change for every open page at once took
about another MiB a page for a moment. With eight pages open the heap ran
out, the actors that were drawing ended (`actor failed: heap exhausted` on
the serial port) and their pages stopped changing.

`P4_ACCEPT_RESERVE_KIB=N` makes the board say no first. While less than N
KiB of heap is free, a new connection is answered

```
HTTP/1.1 503 Service Unavailable
This board has no memory free for another page. Close a page, or try again in a moment.
```

and closed, from a connection that takes no buffers and that the program
never sees (hal/net/net.h, `refuse`). Pages already open go on. The serial
port says how many were refused, at most once in ten seconds. It is not
for `P4_NETWORK=worker`.

With the optional `P4_RENDER_KIB=R`, the handshake must also leave room
for outstanding renders. For example, `P4_ACCEPT_RESERVE_KIB=10240` and
`P4_RENDER_KIB=3072` require 19 MiB free to admit a third connection.
The check counts every established connection across listeners until
local close or reset, including requests still waiting for accept. This
keeps back-to-back handshakes from relying on the same headroom. Half-open
and refused connections do not reserve a render. The check uses division
to avoid overflow on RV32. Omitting R keeps the original fixed floor.

This is a conservative estimate. An idle WebSocket counts too, and a
large page may consume more than the budget. Measure both settings for
the program and the data it will hold.
Build with `SERVER_CFLAGS=-DP4_STATS`, open the pages you want served and
change them all at once; each stats line ends with `free_kib` (now) and
`low_kib` (the least since the line before). `low_kib` is read between
actor turns, so the true low is lower. On 2 January 2027, with Logbook on
two cores: 11264 let five pages in and all five stayed right while the log
was short, but not after it had grown; 16384 let in three to seven and
three sessions still ended once. Leave room.

A session that does end for want of memory no longer leaves a dead page:
the program's live server closes its socket and the page connects again
(FP-RISC `std/live`, from the version that has `_attended`).

The benchmark requires curl with parallel transfers. Columns are HTTP
status, body bytes, connect, first byte and total seconds. The counters
on UART are cumulative since net_start except gap_us, the largest interval
between service calls since the previous report. Reports follow a quiet
interval and need not align exactly with client bursts. See the
[proposal and measurements](../../docs/2027-01-01-ESP32-P4-TWO-CORES-PROPOSAL.md).

## Both cores run the program

`P4_NETWORK=smp` makes the second HP core the runtime's hart 1: actors
run on both, so two pages render at once. The kernel under the program
(hal/os/os.c, the network stack, the Wi-Fi link) was written for one hart
and stays that way behind one lock: each `Os.*` call takes it, and so does
a scheduler that services the link or the descriptor watcher. The hart
that takes interrupts also services the link between actors, at most once
a millisecond, since with two harts both can be busy for a whole render.
Chip revision 1.3, from RAM or from flash (below).
`P4_MANAGER=monitor` works with it (one heartbeat a hart); `selftest`
does not.

On 2 January 2027 (Logbook, 91,857 bytes, accept limit 3, four sweeps;
worst first byte / worst whole page in ms, slow outliers aside):

| Clients | One core | Both cores |
|---|---|---|
| 1 | 258-263 / 313-320 | 257-337 / 319-605 |
| 2 | 529-531 / 634-637 | 323-391 / 424-588 |
| 4 | 1044-1056 / 1243-1249 | 681-736 / 754-800 |
| 8 | 2108-2132 / 2535 | 1422-1479 / 1484-1758 |
| 16 | 6237-6299 / 6536-6566 | 2843-3059 / 2974-3172 |

No TCP resends in any two-core sweep (68 on one core). One two-core sweep
had a 4.2 s page at 8 clients, as one-core sweeps also do now and then.
Not run: a Wi-Fi outage, a long soak, Inventory.

### SMP regression and stress run (3 January 2027)

The descriptor watcher uses the same kernel lock for IRQ acknowledgement,
claim and array growth. `tests/p4-smp.c` exercises that locking path with a
moving test array, scripts both PMU timeout paths and checks the render
budget boundaries. `tests/net.c` checks that a partial ACK of a 503 leaves
only the unacknowledged suffix for retransmission. An ACK covering the body alone
leaves only the original FIN. The host tests inject faults. The board runs
below used normal PMU handshakes.

ESP32-P4 Function EV revision 1.3, 32 MiB PSRAM, pinned FP-RISC
`05678455`, Logbook `63c4d97`, Inventory `2164e4a`. Both apps used
`P4_NETWORK=smp P4_MANAGER=monitor P4_ACCEPT_LIMIT=6`, port 6700,
`-DP4_STATS` and the default TX buffer. Each RAM run used three sweeps
of 1, 2, 4, 8, 16 simultaneous fresh GETs. Each flash run added
`-DP4_PERSIST` and used one forward and one reverse sweep. The initial
stores had no entries or items. Inventory had a disposable test member
and device in the flash run.

| App | Boot | Floor / render KiB | GETs | Full HTTP 200 | HTTP 503 | Slowest 200 |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| Logbook | RAM | 12288 / 4096 | 93 | 36 | 57 | 0.66 s |
| Inventory | RAM | 12288 / 4096 | 93 | 35 | 58 | 1.64 s |
| Logbook | Flash | 10240 / 3072 | 62 | 34 | 28 | 0.99 s |
| Inventory | Flash | 10240 / 3072 | 62 | 30 | 32 | 1.56 s |

In a separate phase on flash, keep two live WebSocket sessions open.
Start eight concurrent fresh GETs with each of five writes, wait until
both sessions show the new record, then repeat. Reboot and check all
five record names from a fresh session. Logbook served 10 more pages
and returned 30 refusals. Inventory served 4 and returned 36 refusals.
Both sessions saw every update and both apps recovered 5/5 records.
No timeouts, watchdog trips, actor failures or storage errors appeared.
Minimum sampled free heap across the two flash phases was 16,576 KiB
for Logbook and 5,768 KiB for Inventory. The admission floor applies at
handshake time only. The 503s protect existing sessions at a substantial
cost to new clients. These short tests do not establish a safe limit for
larger stores or explain every earlier timeout.

### Two cores from flash (2 January 2027)

`P4_NETWORK=smp` builds with `-DP4_PERSIST` and goes into the application
slot as the one-core build does ("Logbook from flash" above). The network
worker stays RAM only.

```sh
umask 077
P4_NETWORK=smp P4_MANAGER=monitor P4_LP_RESET_SECONDS=10 \
P4_ACCEPT_RESERVE_KIB=18432 P4_ACCEPT_LIMIT=8 \
P4_MDNS_NAME=logbook P4_MDNS_PORT=6700 \
SERVER_CFLAGS="-DP4_PERSIST -DP4_SNTP_SERVER=0xa29fc801u" \
  fpr sol tools/build-esp32p4.sol "$OUT" /path/to/logbook/src/logbook.fpr \
    "--port=6700 --address=0.0.0.0 --store=data/logbook.kvlog"
fpr sol tools/p4-flash.sol "$OUT" "$BACKUP/original.bin"
esp --after no_reset write_flash 0xd10000 "$OUT/flash.bin" &&
esp verify_flash 0xd10000 "$OUT/flash.bin"
```

Two things had to change for it.

- **The flash, with two cores** (`core1.inc`, `flash_alone`). The
  stall and release each have bounded waits. Missing stall confirmation
  cancels the operation and clears the request. Failure to resume returns
  an I/O error and blocks further flash operations until reboot. A write
  may already have completed in this case. The loader's flash service
  suspends the second-level cache for each operation, and the kernel runs behind that cache. The hart that asked is
  on the loader's stack in internal memory; the other is stalled by the
  PMU for that one operation (a sector erased, or 256 bytes) and runs
  between operations. Every caller already holds the kernel lock, so the
  two harts never stall each other. With the monitor both heartbeats are
  beaten after each operation: a long save is progress.
- **The second core after a software reset** (`launch_worker`). After
  power-on the core is held in reset and is started from there. After the
  monitor's reset it is not: the reset restarts the chip and leaves that
  bit as the last life set it, and the kernel stopped at "worker did not
  qualify". It is now stalled and put back in reset first.

Measured on the board with that image, fprisc's `std/live` from the
branch that draws a session's first page in its loop:

| | |
|---|---|
| Reset to "ready 6700", both harts started | within 4 s |
| Logbook page, 124,542 bytes, 1 / 2 / 4 clients at once | 0.61 / 0.57 / 0.52-1.12 s |
| 8 clients at once | 1.0-2.5 s, 6 runs |
| 16 clients at once | 0.5-8.6 s, 6 runs of 7 complete |
| 39 entries deleted from a browser one by one, each a save | all saved; 2 left after a reset |
| 8 pages opened and adding an entry at once | 7 let in, 1 told "no memory", the 7 agree |
| Hart 0 stopped on purpose (`P4_LP_TRY=2`, reset after 5 s) | reset, booted from flash, served again; three times, then watched only |

The seventh 16-client run, the first after a flash write, had 7 fetches
of 16 time out at 25 s with nothing on the serial port; four runs after a
reset and two others did not. Not explained. In the 8-page run the heap
did run out for a moment (five `actor failed: send: no block for the
message slab`): those sessions ended, their pages connected again, and all
seven showed the same page 9 s later. The reserve is too small for seven
pages of this size to redraw at once, and 18432 is as measured for a page
of two entries: at forty entries (420 kB) it let four pages in.

Not run: a power cut during a save, a save longer than the monitor's
limit with the beats taken out (to see the beats are what saves it), hart
1 as the one that saves (nothing picks the hart), a soak.

## LP management processor

For a worker build (RAM only) or an smp build above, set `P4_MANAGER=monitor` for
normal supervision or `P4_MANAGER=selftest` for a boot that deliberately
stalls each HP core in turn before Wi-Fi join. The default is `off`.
The self-test requires both trips and both recoveries before continuing.
The image includes a separate RV32 Builtin ELF converted to a binary and
embedded in the HP kernel. Use a new private build directory per mode.
Do not flash these images.

```sh
umask 077
P4_MANAGER=monitor P4_NETWORK=worker P4_ACCEPT_LIMIT=3 \
  fpr sol tools/build-esp32p4.sol "$OUT" ../logbook/src/logbook.fpr \
  "--port=6700 --address=0.0.0.0"
qhost p4load "$PORT" "$OUT/loader.bin" "$OUT/kernel.bin" --seconds 120
```

The UART reports `tick`, `scheduler=age/peak/trips`,
`network=age/peak/trips`, and the sampled cumulative RX and TX frame
counts. Age and peak are in approximately 10 ms samples, capped at 300.
A trip is a diagnostic event. There is no automatic reset. The worker
reports progress from inside a reconnect, so an outage alone is not a trip. The self-test
leaves both peaks at 300 and both trip counts at one. Use monitor mode
for clean peak measurements.

### Reset, seconds, a light and a button

The same LP program does three more things when the build asks, all on
its own clock, so they go on when both HP cores have stopped:

- `P4_LP_RESET_SECONDS=N` (4 or more): a hart with no progress for N
  seconds gets the whole board reset. The reason is left in LP_STORE0
  for the next boot to print; after three LP resets in a row with no boot
  lasting a minute between, the next boot is watched but not reset.
- It counts seconds since it started (`up=` in the UART report).
- `P4_LP_LIGHT_PIN=P` drives pad P: on for half of each second while all
  is well, five flashes a second while a hart is in alarm.
  `P4_LP_BUTTON_PIN=P` reads a button from pad P to ground: a press (30 ms
  to 3 s) is counted (`presses=`), a 3 s hold resets the board, once a hold.
  Pads 0 to 15 are the LP core's; which are free is the board's wiring.

`P4_LP_TRY=1` or `2` is the on-board check with nothing wired (the HP side
counts the light's changes and works the button's pull): 1 presses, then
holds; 2 stops hart 0. On 2 January 2027, pads 4 and 5, reset after 5 s:
the light changed 10 times in 5 s, the press was counted, the hold reset
the board once and so did the stopped hart (`rst:0x3 (SW_SYS_RESET)`).
After a RAM load the reset ends in the ROM's download mode, because that
is how the board was started. From flash the board boots again and the
next boot prints the reason ("the last reset was the LP's: hart 0 made no
progress, 1 in a row"); see "Two cores from flash". The program has no way
to read the press count yet: it is on the UART only.

With FPRISC_ROOT set, the regression needs the RISC-V compiler and
qemu-system-riscv32. It needs neither the board nor Wi-Fi credentials.

```sh
fpr sol tools/p4-lp-test.sol NEW_TEST_DIRECTORY
```
