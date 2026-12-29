# Intent: Build a QOS kernel for the Spectre-SPU whose program is a server
# written for a hosted machine (logbook, inventory): the QOS board layer,
# runtime and UART link, with the hosted primitives of hal/os/os.c so the
# program's source is used unchanged.
# Owns: the server profile's inputs and flags. The loader stages, the link
# script and the helpers are the Spectre-MPU's (the SPU keeps its memory
# map and boot ROM), so this follows tools/build-spectre-mpu.sol closely.
# FPRISC_ROOT=... fpr sol tools/build-spectre-spu.sol HDL_ROOT NEW_OUTPUT ENTRY.fpr [ARGUMENTS [SEED_DIR]]
#   ENTRY.fpr   the program's entry file, as the project builds it
#   ARGUMENTS   one string, split at spaces: what Sys.args gives the program
#   SEED_DIR    a folder whose files the program finds in its file system at
#               start, under the same relative paths. The board has no disk:
#               files live in memory and what the program writes is lost at
#               power-off, so a store that must exist beforehand comes this way.
# SPECTRE_MHZ names the board's clock (default 54).
B = use "sol/lib/build".
K = use "sdk/sdk".
S = use "../hal/spectre/actors/spectre-build".
V = use "../hal/os/server-build".

clockMHz = B.setting "SPECTRE_MHZ" "54".
# SERVER_BAUD is the link's rate once the kernel runs (default 115200, the
# loader's): pass the same to qhost serve --baud.
baud = B.setting "SERVER_BAUD" "115200".
# SERVER_MARCH picks the instruction set: the core takes compressed
# instructions too (hdl components/staged-rv32imac).
march = B.setting "SERVER_MARCH" "rv32im_zicsr_zifencei".
stage bsp work name origin limit =
  _ = B.inDirectory work [] [S.cc,"-DCORE_MHZ={clockMHz}","-DSPU_SERVER","-march={march}","-mabi=ilp32","-Os","-ffreestanding","-nostdlib","-mno-relax",
    "-msmall-data-limit=0","-I.","-T","{bsp}/boot.ld","-Wl,--defsym=ORIGIN_ADDR={origin},--defsym=LIMIT={limit}",
    "{bsp}/entry.S","{bsp}/{name}.c","-o","{name}.elf"];
  B.inDirectory work [] [S.objcopy,"-O","binary","-j",".text","{name}.elf","{name}.bin"].

server root fpr mpu work entry arguments =
  actors = "{root}/hal/spectre/actors";
  env = [("FPR_HOME",root),("FPR_PATH",fpr),("FPR_FOREIGN","{root}/core/foreign.fpr"),("LC_ALL","C.UTF-8")];
  K.mkdirs "{work}/system";
  K.mkdirs "{work}/src/machine/tangnano20k";
  K.copyTree "{fpr}/runtime" "{work}/src/runtime";
  K.copyTree "{fpr}/machine/virt" "{work}/src/machine/virt";
  K.copy "{fpr}/machine/tangnano20k/crt0.S" "{work}/src/machine/tangnano20k/crt0.S";
  B.inDirectory work [] [S.cc,"-E","-P","-I.","-DSPU_SERVER","{mpu}/system.ld.S","-o","src/machine/tangnano20k/link.ld"];
  K.copy "{actors}/atomic.c" "{work}/atomic.c";
  B.inDirectory root env (K.solCommand root + ["tools/board.sol","{root}/bsp/spectre-spu/server.json","{work}/board-devices"]);
  # The program is compiled from where its project is, so its own modules resolve.
  _ = B.inDirectory "{work}/system" [("FPR_PATH",fpr),("LC_ALL","C.UTF-8")] ["{fpr}/fpr","compile","--system=qos-native","--target=rv32",
    "--prelude={fpr}/core/prelude.fpr",entry,"app.s"];
  # No process is loaded and none sends packed messages to another image:
  # the memory sizes are the 8 MiB board's (spectre-build.sol smallMemory).
  opts = S.smallMemory + S.words (B.setting "SERVER_CFLAGS" "") + (if baud == "115200" then [] else ["-DSPU_BAUD={baud}u"]) + ["-DFPR_MSG_PACK=0","-DSPECTRE_QLINK","-DSPECTRE_MPU","-DOS_ARGS=\"{arguments}\"","-I.","-I{mpu}","-I{actors}","-I{root}/hal/link","-I{root}/hal/os"];
  inputs = List.concat [S.boardDevices work,["{root}/hal/link/qlink_sruart.c","{root}/hal/link/qlink_sock.c","{root}/hal/os/os.c","{root}/hal/os/ramfs.c","{root}/hal/os/csprng.c","{work}/seed.S",
    "{root}/hal/core/lifecycle.c","{root}/hal/virt/plic.c","{actors}/system/hal.c","system/app.s"],S.units work "system"];
  S.linkWithClock clockMHz opts work march (S.withMod + ["bits"]) inputs "system/fs".

>! (hdl,output,entry,arguments,seed) = case args Unit of
      [h,d,e] -> (K.realpath h,d,K.realpath e,"","")
    | [h,d,e,a] -> (K.realpath h,d,K.realpath e,a,"")
    | [h,d,e,a,s] -> (K.realpath h,d,K.realpath e,a,K.realpath s)
    | _ -> error "usage: build-spectre-spu.sol HDL_ROOT NEW_OUTPUT ENTRY.fpr [ARGUMENTS [SEED_DIR]]";
  root = K.qosRoot;
  fpr = K.fpriscRoot root;
  mpu = "{root}/bsp/spectre-mpu";
  K.check "expected a new build directory" (not (K.pathExists output));
  K.check "an argument holds a double quote or a backslash, which the build cannot pass on" (not (String.contains "\"" arguments) and not (String.contains "\\" arguments));
  print "Spectre-SPU {clockMHz} MHz";
  K.mkdirs output;
  work = K.realpath output;
  # The SPU's address map is the Spectre-MPU's less the graphics pages
  # (hdl boards/tangnano20k/spectre-spu/soc.fpr), so the kernel reads the
  # same generated header. Nothing here uses a graphics address.
  map = "{hdl}/boards/tangnano20k/spectre-mpu/firmware/registers.fpr";
  header = K.commandIn hdl ["/usr/bin/env","-u","FPR_HOME","-u","FPR_PATH","-u","FPR_FOREIGN","-u","FPRISC_ROOT","fpr","run",map];
  K.check "missing HDL memory map" (String.contains "#define MPU_SCAN_BASE " header);
  K.writeText "{work}/mpu.h" header;
  fast = K.defineOf "MPU_FAST" header;
  _ = stage mpu work "ram" fast "12288";
  K.writeText "{work}/seed.S" (V.seedTable seed);
  server root fpr mpu work entry arguments >>
  B.command ["riscv64-unknown-elf-size","{work}/system/fs.elf"] >>
  print "System SHA256 {K.sha256 "{work}/system/fs.bin"}".
