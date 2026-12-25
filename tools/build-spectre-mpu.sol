# Generate the SD boot ROM and System.qa kernel without touching any media.
# The kernel and ROM share the header emitted from the HDL fabric map.
# FPRISC_ROOT=... fpr sol tools/build-spectre-mpu.sol HDL_ROOT NEW_OUTPUT
B = use "sol/lib/build".
K = use "sdk/sdk".
S = use "../hal/spectre/actors/spectre-build".

# This board uses the HDL QOS image. Other Spectre boards keep their clocks.
clockMHz = B.setting "SPECTRE_MHZ" "72".
stage bsp work name origin limit march =
  _ = B.inDirectory work [] [S.cc,"-DCORE_MHZ={clockMHz}","-march={march}","-mabi=ilp32","-Os","-ffreestanding","-nostdlib","-mno-relax",
    "-msmall-data-limit=0","-I.","-T","{bsp}/boot.ld","-Wl,--defsym=ORIGIN_ADDR={origin},--defsym=LIMIT={limit}",
    "{bsp}/entry.S","{bsp}/{name}.c","-o","{name}.elf"];
  B.inDirectory work [] [S.objcopy,"-O","binary","-j",".text","{name}.elf","{name}.bin"].

registry root work env =
  names = ["TUIAppLauncher","HelloProc"];
  dir = "{work}/sysbuild";
  _ = K.mkdirs dir;
  _ = List.map (fn name -> B.inDirectory root env (K.solCommand root +
    ["tools/qa-placeholder.sol","apps/{name}.toml","{dir}/{name}.qa"])) names;
  B.inDirectory root env (K.solCommand root + ["tools/qa-registry.sol","{dir}/apps_data.c"] + List.map (fn name -> "{dir}/{name}.qa") names).

system root fpr bsp work mode =
  game = mode == "game";
  bench = mode == "retained-test";
  cached = bench or mode == "retained";
  handoff = cached or mode == "handoff" or mode == "handoff-test";
  paged = handoff or mode == "paged" or mode == "paged-test";
  installed = paged or mode == "windows-sd" or mode == "windows-sd-test";
  pin = K.envText "DESKTOP_CRC32";
  # Which installed app pack the pin names. Unset is the first.
  slot = K.envText "HANDOFF_SLOT";
  _ = K.check "HANDOFF_SLOT must be one digit from 0 to 5" (slot == "" or (String.len slot == 1 and String.at slot 0 >= 48 and String.at slot 0 <= 53));
  _ = if installed then K.check "DESKTOP_CRC32 must be eight lowercase hex digits" (String.len pin == 8 and List.all (fn c -> (c >= 48 and c <= 57) or (c >= 97 and c <= 102)) (String.codes pin)) else Unit;
  windows = installed or mode == "windows" or mode == "windows-test";
  desktop = game or windows or mode == "hud" or mode == "desktop" or mode == "desktop-test";
  app = desktop or mode == "display";
  graphics = mode == "graphics";
  soak = mode == "parity" or graphics or mode == "soak" or mode == "upgrade";
  counter = mode != "system";
  config = if handoff then "handoff" else if paged then "paged" else if game then "game" else if desktop then "desktop" else if app then "counter" else if graphics then "graphics" else if soak then "soak" else if counter then "counter" else "board";
  entry = if bench then "tests/mpuresponse" else if handoff then "bsp/spectre-mpu/handoffcard" else if paged then "bsp/spectre-mpu/pagecard" else if windows then "bsp/spectre-mpu/windows" else if mode == "hud" then "bsp/spectre-mpu/hud" else if game then "bsp/spectre-mpu/game" else if mode == "parity" then "tests/mpuparity" else if desktop then "bsp/spectre-mpu/desktop" else if app then "tests/mpudisplay" else if graphics then "tests/mpugraphics" else if mode == "upgrade" then "tests/counterupgrade" else if soak then "tests/countersoak" else if counter then "tests/nativecounter" else "programs/system";
  disk = if counter then "volume" else "sd";
  actors = "{root}/hal/spectre/actors";
  env = [("FPR_HOME",root),("FPR_PATH",fpr),("FPR_FOREIGN","{root}/core/foreign.fpr"),("LC_ALL","C.UTF-8")];
  _ = K.mkdirs "{work}/system";
  _ = K.mkdirs "{work}/src/machine/tangnano20k";
  _ = K.copyTree "{fpr}/runtime" "{work}/src/runtime";
  _ = K.copyTree "{fpr}/machine/virt" "{work}/src/machine/virt";
  _ = K.copy "{fpr}/machine/tangnano20k/crt0.S" "{work}/src/machine/tangnano20k/crt0.S";
  _ = B.inDirectory work [] [S.cc,"-E","-P","-I.",(if handoff then "-DMPU_HANDOFF" else if installed then "-DMPU_DESKTOP_SD" else if game then "-DMPU_GAME" else if desktop then "-DMPU_DESKTOP" else if app then "-DMPU_DISPLAY_APP" else if soak then "-DMPU_SOAK" else "-UMPU_SOAK"),"{bsp}/system.ld.S","-o","src/machine/tangnano20k/link.ld"];
  _ = K.copy "{actors}/atomic.c" "{work}/atomic.c";
  _ = B.inDirectory root env (K.solCommand root + ["tools/board.sol","{bsp}/{config}.json","{work}/board-devices"]);
  _ = registry root work env;
  _ = B.inDirectory "{work}/system" env ["{fpr}/fpr","compile","--system=qos-native","--target=rv32",
    "--prelude={fpr}/core/prelude.fpr","{root}/{entry}.fpr","app.s"];
  telemetry = if soak or app then [(if game then "-DMPU_GAME" else if desktop then "-DMPU_DESKTOP" else if app then "-DMPU_DISPLAY_APP" else "-DMPU_SOAK"),"-Wl,--wrap=buddy_alloc,--wrap=buddy_alloc_try,--wrap=buddy_realloc","{bsp}/metrics.c"] else [];
  # Headless launches leave unrelated kernel messages on separate slabs.
  # A focused client polls continuously. Each unpacked poll can retain
  # a whole slab until Graphics tidies its mailbox. Apply the same
  # packed 4 KiB profile to standalone surfaces and the desktop.
  interactive = app or graphics;
  slabs = if interactive then List.map (fn flag -> if flag == "-DFPR_MSG_SLAB_SZ=16376" then "-DFPR_MSG_SLAB_SZ=4088" else flag) S.smallMemory else S.smallMemory;
  opts = (if slot == "" then [] else ["-DHANDOFF_SLOT={slot}"]) + (if cached then ["-DMPU_RETAINED"] else []) + (if handoff then ["-DMPU_HANDOFF","-DMPU_GAME","-DFPR_IMAGE_WINDOW_START=0x80360000u","-DFPR_IMAGE_WINDOW_END=0x80600000u"] else []) + (if paged then ["-DMPU_PAGE_DISK"] else []) + (if installed then ["-DMPU_DESKTOP_SD","-DDESKTOP_IMAGE_CRC=0x{pin}u"] else []) + (if bench or mode == "windows-test" or mode == "windows-sd-test" or mode == "paged-test" or mode == "handoff-test" then ["-DMPU_WINDOW_TEST"] else []) + (if windows then ["-DMPU_HUD","-DMPU_WINDOWS"] else if mode == "hud" then ["-DMPU_HUD"] else []) + (if game then ["-DFPR_IMAGE_WINDOW_START=0x802c1000u","-DFPR_IMAGE_WINDOW_END=0x80600000u"] else []) + (if mode == "desktop-test" then ["-DMPU_TEST_NOTE"] else []) + (if interactive then [] else ["-DFPR_MSG_PACK=0"]) + slabs + (if counter then [] else ["-DSPECTRE_MPU_MIRROR"]) + ["-DSPECTRE_QLINK","-DSPECTRE_MPU","-I.","-I{bsp}","-I{actors}","-I{root}/hal/link"];
  surface = if app then [(if installed then "{bsp}/desktop_sd.c" else "{bsp}/volume.c"),"{bsp}/surface.c","{bsp}/displaycheck.c"] else if graphics then ["{bsp}/surface.c","{bsp}/displaycheck.c"] else ["{bsp}/{disk}.c"];
  inputs = List.concat [(if game then ["{bsp}/game.c"] else []),(if mode == "parity" then ["{root}/tests/mpuparity.c"] else []),surface,telemetry,S.boardDevices work,["{root}/hal/link/qlink_sruart.c"],S.qosKernelAt root work,
    (if counter then [] else ["{bsp}/display.c"]),["{actors}/system/hal.c","system/app.s"],S.units work "system"];
  S.linkWithClock clockMHz opts work "rv32im_zicsr_zifencei" (S.withMod + ["bits"]) inputs "system/fs".

>! (hdl,output,mode) = case args Unit of
      [h,d] -> (K.realpath h,d,"system")
    | [h,d,"counter"] -> (K.realpath h,d,"counter")
    | [h,d,"soak"] -> (K.realpath h,d,"soak")
    | [h,d,"upgrade"] -> (K.realpath h,d,"upgrade")
    | [h,d,"graphics"] -> (K.realpath h,d,"graphics")
    | [h,d,"desktop-test"] -> (K.realpath h,d,"desktop-test")
    | [h,d,"parity"] -> (K.realpath h,d,"parity")
    | [h,d,"retained"] -> (K.realpath h,d,"retained")
    | [h,d,"retained-test"] -> (K.realpath h,d,"retained-test")
    | [h,d,"handoff"] -> (K.realpath h,d,"handoff")
    | [h,d,"handoff-test"] -> (K.realpath h,d,"handoff-test")
    | [h,d,"game"] -> (K.realpath h,d,"game")
    | [h,d,"paged"] -> (K.realpath h,d,"paged")
    | [h,d,"paged-test"] -> (K.realpath h,d,"paged-test")
    | [h,d,"windows-sd-test"] -> (K.realpath h,d,"windows-sd-test")
    | [h,d,"windows-sd"] -> (K.realpath h,d,"windows-sd")
    | [h,d,"windows-test"] -> (K.realpath h,d,"windows-test")
    | [h,d,"windows"] -> (K.realpath h,d,"windows")
    | [h,d,"hud"] -> (K.realpath h,d,"hud")
    | [h,d,"desktop"] -> (K.realpath h,d,"desktop")
    | [h,d,"display"] -> (K.realpath h,d,"display")
    | _ -> error "usage: build-spectre-mpu.sol HDL_ROOT NEW_OUTPUT [counter|soak|upgrade|graphics|display|hud|windows|windows-test|windows-sd|windows-sd-test|paged|paged-test|handoff|handoff-test|retained|retained-test|desktop|desktop-test|parity|game]";
  root = K.qosRoot;
  fpr = K.fpriscRoot root;
  bsp = "{root}/bsp/spectre-mpu";
  _ = K.check "expected a new build directory" (not (K.pathExists output));
  # 81 is a clock under qualification: see the HDL clock ceiling record.
  _ = K.check "Spectre-MPU requires SPECTRE_MHZ=54, 72 or 81" (clockMHz == "54" or clockMHz == "72" or clockMHz == "81");
  _ = print "Spectre-MPU {clockMHz} MHz";
  _ = K.mkdirs output;
  work = K.realpath output;
  map = "{hdl}/boards/tangnano20k/spectre-mpu/firmware/registers.fpr";
  _ = B.inDirectory hdl [] ["/usr/bin/env","-u","FPR_HOME","-u","FPR_PATH","-u","FPR_FOREIGN","-u","FPRISC_ROOT","fpr","--version"];
  header = K.commandIn hdl ["/usr/bin/env","-u","FPR_HOME","-u","FPR_PATH","-u","FPR_FOREIGN","-u","FPRISC_ROOT","fpr","run",map];
  _ = K.check "missing HDL memory map" (String.contains "#define MPU_SCAN_BASE " header);
  _ = K.writeText "{work}/mpu.h" header;
  _ = stage bsp work "rom" "0" "4096" "rv32im_zicsr_zifencei";
  fast = K.defineOf "MPU_FAST" header;
  _ = stage bsp work "ram" fast "12288" "rv32im_zicsr_zifencei";
  _ = stage bsp work "probe" fast "12288" "rv32imac_zicsr_zifencei";
  _ = print "ROM SHA256 {K.sha256 "{work}/rom.bin"}";
  _ = system root fpr bsp work mode;
  _ = B.command ["riscv64-unknown-elf-size","{work}/system/fs.elf"];
  print "System SHA256 {K.sha256 "{work}/system/fs.bin"}".
