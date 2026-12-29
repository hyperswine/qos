# Wrap a fresh PSRAM build and prepare the initial OTA layout. No device access.
B = use "sol/lib/build".
K = use "sdk/sdk".
S = use "../hal/spectre/actors/spectre-build".

>! (work,backup) = case args Unit of
    [d,b] -> (K.realpath d,K.realpath b)
  | _ -> error "usage: p4-flash.sol BUILD_DIRECTORY ORIGINAL_BACKUP";
  root = K.qosRoot;
  board = "{root}/hal/esp32p4";
  crypto = S.words (String.trim (K.command ["pkg-config","--cflags","--libs","libcrypto"]));
  B.inDirectory work [] (["cc","{root}/tools/p4-layout.c","-o","p4-layout","-lz"] + crypto) >>
  B.inDirectory work [] ["./p4-layout"] >>
  B.inDirectory work [] ([S.cc,"-march=rv32imc_zicsr_zifencei","-mabi=ilp32","-Os","-ffreestanding",
    "-nostdlib","-mno-relax","-msmall-data-limit=0","-ffunction-sections","-fdata-sections",
    "-Wall","-Wextra","-include","crc.h","-T{board}/flash.ld","-Wl,--gc-sections"] +
    List.map (fn file -> "{board}/{file}") ["start.S","trap.c","board.c","clock.c","psram.c","flash.c","payload.S"] +
    ["-lgcc","-o","flash.elf"]) >>
  B.inDirectory work [] ["/usr/bin/env","esptool.py","--chip","esp32p4","elf2image","--flash_size","32MB","-o","flash.bin","flash.elf"] >>
  B.inDirectory work [] ["./p4-layout",backup].
