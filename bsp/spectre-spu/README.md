# Spectre-SPU: a server program as the kernel's program

The Spectre-SPU (hdl `boards/tangnano20k/spectre-spu`) is a headless
RISC-V system on a Tang Nano 20K: 8 MiB of SDRAM, one UART, no disk and no
network. This profile runs a server written for a hosted machine (Logbook,
Inventory) on it unchanged: the program is the kernel's program, and the
`Os.*` and `Sys.*` primitives a hosted machine gives it are C here.

| What the program asks for | What answers | File |
|---|---|---|
| files and folders | a file tree in memory; lost at power-off | `hal/os/ramfs.c` |
| files that must exist at start | a folder embedded in the image at build time | `tools/build-spectre-spu.sol` `SEED_DIR` |
| listen, accept, read, write | the UART link's SOCKETS channel; the host listens and relays | `hal/link/qlink_sock.c`, `tools/qhost` `serve` |
| `/dev/urandom` | ChaCha20 seeded with 32 bytes of the host's randomness each session | `hal/os/csprng.c` |
| wall clock | the host's, over the link's clock channel | `hal/os/os.c` |
| other programs, outgoing connections, a descriptor watcher | an `Err` that says the board has none | `hal/os/os.c` |

`hal/os/osnet.h` is the line between the primitives and whatever carries
connections, so a board with a real network implements that header and
keeps `os.c`.

## Build, load, serve

```sh
FPRISC_ROOT=... fpr sol tools/build-spectre-spu.sol HDL_ROOT NEW_DIR \
    /path/to/logbook/src/logbook.fpr "--port=6700 --address=0.0.0.0 --store=data/logbook.kvlog"
python3 HDL_ROOT/tools/spectre-mpu/ram.py FTDI_SERIAL NEW_DIR/ram.bin NEW_DIR/system/fs.bin \
    --spu-server --sram HDL_ROOT/build/spectre-spu/NAME/spu.fs
qhost serve /dev/cu.usbserial-... --spectre-spu --map 6700:16700
```

Settings read from the environment by the build: `SPECTRE_MHZ` (default
54), `SERVER_MARCH` (default `rv32im_zicsr_zifencei`; the core also takes
`rv32imac_zicsr_zifencei`, which made Inventory's image 16% smaller),
`SERVER_BAUD` (default 115200; give `qhost serve --baud` the same),
`SERVER_CFLAGS` (`-DOS_TRACE` prints a letter and the free memory in KiB at
each traced primitive).

## Limits

- Memory is the board's 8 MiB, image included. Logbook fits. Inventory
  starts and listens, and its first page runs out (30 December 2026).
  On the ESP32-P4 (`hal/esp32p4/README.md`, 32 MiB, 360 MHz, Wi-Fi) the
  same kernel serves both; Logbook's first page takes 0.6 s there against
  4.0 s here.
- The link is the network: at 1,000,000 baud a 92 KB page takes 1.6 s to
  cross after the program has made it.
- Nothing announces a ready connection, so `std/poller` polls on a timer.
- The seed for `/dev/urandom` crosses the UART cable in the clear. That is
  sound for a board on the tester's desk and nothing more.

## Tests

`tests/ramfs.c` and `tests/csprng.c` run on the host; each file's header
has the command.
