#!/bin/bash
# Wrap the PSRAM kernel produced by build-esp32p4.sol. No device access.
set -eu
umask 077
board=$(cd "$(dirname "$0")/../hal/esp32p4" && pwd)
cd "$1"
python3 - "$board/../../tools/p4-layout.py" <<'PYTHON'
import runpy, sys
layout = runpy.run_path(sys.argv[1])
with open("layout.bin", "wb") as f:
    f.write(layout["table"](layout["FACTORY"] + layout["EXTRA"]))
PYTHON
crc=$(python3 -c 'import zlib; print(hex(zlib.crc32(open("kernel.bin","rb").read())))')
riscv64-unknown-elf-gcc -march=rv32imc_zicsr_zifencei -mabi=ilp32 -Os -ffreestanding \
  -nostdlib -mno-relax -msmall-data-limit=0 -ffunction-sections -fdata-sections \
  -Wall -Wextra -DIMAGE_CRC="$crc" -T"$board/flash.ld" -Wl,--gc-sections \
  "$board"/{start.S,trap.c,board.c,clock.c,psram.c,flash.c,payload.S} -lgcc -o flash.elf
esptool.py --chip esp32p4 elf2image --flash_size 32MB -o flash.bin flash.elf
