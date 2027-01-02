# Intent: Build a QOS kernel for the ESP32-P4 Function EV board whose program
# is a server written for a hosted machine (logbook, inventory), as
# tools/build-spectre-spu.sol does for the Spectre-SPU: the same runtime,
# hosted primitives (hal/os/os.c) and program source, on this board's hooks
# (hal/esp32p4/kernel.c) with connections over the C6's Wi-Fi (hal/net).
# Owns: this profile's inputs and flags, and the loader image.
# FPRISC_ROOT=... P4_WIFI_ENV=FILE fpr sol tools/build-esp32p4.sol NEW_OUTPUT ENTRY.fpr [ARGUMENTS [SEED_DIR]]
#   P4_WIFI_ENV a file with the lines WIFI_SSID=... and WIFI_PASSWORD=...
#               (everything after the first = is the value). The network's
#               name and passphrase end up in NEW_OUTPUT/wifi_secret.h and
#               inside kernel.bin: keep NEW_OUTPUT out of any repository.
#   P4_MANAGER off (default), monitor or selftest. monitor needs worker or
#               smp; selftest needs worker.
#   P4_LP_RESET_SECONDS with P4_MANAGER=monitor: the LP core resets the
#               board when a hart has made no progress for this long (4 or
#               more; the alarm alone is at 3). Unset: it never resets.
#   P4_LP_LIGHT_PIN, P4_LP_BUTTON_PIN pads 0 to 15 for the LP core's status
#               light (driven high to light) and button (to ground). The
#               board's own wiring decides which are free.
#   P4_NETWORK single (default), worker (the second core runs the network)
#               or smp (both cores run the program's actors). Both need
#               chip revision 1.3. worker is RAM only; smp also runs from
#               flash (SERVER_CFLAGS=-DP4_PERSIST, tools/p4-flash.sol).
#   P4_ACCEPT_LIMIT maximum connections open in the app per listener,
#               e.g. 3 for the page benchmarks. Default: no extra limit.
#   P4_ACCEPT_RESERVE_KIB with less than this much heap free, a new
#               connection is answered "503, no memory for another page"
#               and closed, and the log says so. Measure it for the
#               program (hal/esp32p4/README.md). Default: never refuses.
#               Not with P4_NETWORK=worker, whose network core may not
#               ask the allocator.
#   P4_RENDER_KIB extra heap headroom per queued or active connection,
#               including the candidate. Requires P4_ACCEPT_RESERVE_KIB.
#   SERVER_CFLAGS=-DP4_STATS prints TCP counters and free memory after
#               quiet intervals.
#   P4_NET_TX_BUFFER bytes each open connection keeps for what its peer has
#               not acknowledged (default 131072). A program that writes a
#               page larger than this is sent a bufferful a round trip,
#               and a round trip over the Wi-Fi is 4 ms or more: the
#               Logbook page (92 kB) took 0.13-0.15 s to send with the
#               stack's own 5,840 bytes and 0.06 s with 32 KiB or more;
#               Inventory's (148 kB) 0.13 s with 32 KiB and 0.10 s with
#               this. The cost is this much heap per open connection.
#   P4_MDNS_NAME one DNS label (letters, digits, hyphens; 1 to 63 bytes).
#               When set the board answers to NAME.local and advertises an
#               HTTP service called NAME on P4_MDNS_PORT (hal/net/mdns.inc),
#               so a machine on the same network finds it without knowing
#               its address. Unset: no mDNS. P4_MDNS_PORT is required with
#               it and is the port the program listens on.
#   ENTRY.fpr, ARGUMENTS, SEED_DIR as for build-spectre-spu.sol.
# Makes NEW_OUTPUT/loader.bin (for the ROM downloader: esptool load_ram) and
# NEW_OUTPUT/kernel.bin (which the loader takes over the UART). Nothing here
# writes the board's flash.
B = use "sol/lib/build".
K = use "sdk/sdk".
S = use "../hal/spectre/actors/spectre-build".
LP = use "../hal/esp32p4/lp/build".
V = use "../hal/os/server-build".

# The HP core is rv32imafc; the runtime keeps no float state, so the
# soft-float ABI and no F.
march = "rv32imac_zicsr_zifencei".
# the board hooks hal/esp32p4/kernel.c supplies in place of the virt layer's
unused = List.map (fn name -> "-Dhal_{name}=virt_{name}") ["mtime","timer_arm","timer_park","ipi_send","ipi_clear","putc","poweroff","wfi_enable","wfi"].

# NAME=value lines of the Wi-Fi file as C byte lists, so no character of a
# name or passphrase needs escaping.
secretHeader path =
  rows = List.filter (fn l -> String.contains "=" l and not (String.startsWith "#" (String.trim l))) (String.lines (K.readText path));
  valueOf name = case List.filter (fn l -> String.startsWith "{name}=" l) rows of
      [l] -> String.slice l (String.len name + 1) (String.len l)
    | [] -> error "{path} has no {name}= line"
    | _ -> error "{path} has more than one {name}= line";
  bytes text = "{openBrace}{String.join "," (List.map (fn c -> "{c}") (String.codes text))}{closeBrace}";
  ssid = valueOf "WIFI_SSID";
  pass = valueOf "WIFI_PASSWORD";
  _ = K.check "WIFI_SSID is empty or longer than the 32 bytes a network name can have" (String.len ssid > 0 and String.len ssid <= 32);
  _ = K.check "WIFI_PASSWORD is empty or longer than the 64 bytes WPA allows" (String.len pass > 0 and String.len pass <= 64);
  "#define WIFI_SSID_BYTES {bytes ssid}\n#define WIFI_PASSWORD_BYTES {bytes pass}\n".
openBrace = String.fromCode 123.
closeBrace = String.fromCode 125.

# The name is checked here so a bad one stops the build, not the board.
mdnsFlags =
  name = B.setting "P4_MDNS_NAME" "";
  port = B.setting "P4_MDNS_PORT" "";
  plain c = (c >= 48 and c <= 57) or (c >= 65 and c <= 90) or (c >= 97 and c <= 122) or c == 45;
  if name == "" then [] else (
    _ = K.check "P4_MDNS_NAME must be 1 to 63 letters, digits or hyphens: it is one DNS label" (String.len name <= 63 and List.all plain (String.codes name));
    _ = K.check "P4_MDNS_PORT must be the program's port, 1 to 65535, when P4_MDNS_NAME is set" (case Try.parseInt port of Ok n -> n >= 1 and n <= 65535 | Err _ -> False);
    ["-DP4_MDNS_NAME=\"{name}\"","-DP4_MDNS_PORT={port}"]).

loader p4 work =
  _ = B.inDirectory work [] [S.cc,"-march=rv32imc_zicsr","-mabi=ilp32","-Os","-ffreestanding","-nostdlib","-mno-relax","-msmall-data-limit=0",
    "-ffunction-sections","-fdata-sections","-Wall","-Wextra","-I{p4}","-T","{p4}/ram.ld","-Wl,--gc-sections",
    "{p4}/start.S","{p4}/trap.c","{p4}/board.c","{p4}/clock.c","{p4}/psram.c","{p4}/loader.c","-lgcc","-o","loader.elf"];
  B.inDirectory work [] ["/usr/bin/env","esptool.py","--chip","esp32p4","elf2image","--flash_size","32MB","-o","loader.bin","loader.elf"].

networkMode = case B.setting "P4_NETWORK" "single" of
    "single" -> []
  | "worker" -> ["-DP4_NET_CORE","-DP4_TWO_CORES"]
  | "smp" -> ["-DP4_SMP","-DP4_TWO_CORES","-DOS_KERNEL_LOCK","-UFPR_NHARTS","-DFPR_NHARTS=2"]
  | _ -> error "P4_NETWORK must be single, worker or smp".
admission = case B.setting "P4_ACCEPT_LIMIT" "" of
    "" -> []
  | value -> case Try.parseInt value of
      Ok n -> if n > 0 then ["-DNET_ACCEPT_LIMIT={n}"] else error "P4_ACCEPT_LIMIT must be positive"
    | Err _ -> error "P4_ACCEPT_LIMIT must be a positive integer".

# A whole number in a setting, as a -D, or nothing when the setting is unset.
numbered name low high = case B.setting name "" of
    "" -> []
  | value -> case Try.parseInt value of
      Ok n -> if n >= low and n <= high then ["-D{name}={n}"] else error "{name} must be {low} to {high}"
    | Err _ -> error "{name} must be a whole number".
# Optional extra KiB per outstanding connection including the candidate.
reserveFlags =
  floorFlags = numbered "P4_ACCEPT_RESERVE_KIB" 1 4194303;
  renderFlags = numbered "P4_RENDER_KIB" 1 4194303;
  _ = K.check "P4_RENDER_KIB requires P4_ACCEPT_RESERVE_KIB" (renderFlags == [] or floorFlags != []);
  floorFlags + renderFlags.
# The alarm is at 3 s, so a reset figure starts above it; a day is the most
# the age counter is asked to hold. Pads 0 to 15 are the LP core's.
lpFlags = numbered "P4_LP_RESET_SECONDS" 4 86400 + numbered "P4_LP_LIGHT_PIN" 0 15 + numbered "P4_LP_BUTTON_PIN" 0 15 + numbered "P4_LP_TRY" 1 2.

managerFlags = case B.setting "P4_MANAGER" "off" of
    "off" -> []
  | "monitor" -> ["-DP4_MANAGER"]
  | "selftest" -> ["-DP4_MANAGER","-DP4_MANAGER_TEST"]
  | _ -> error "P4_MANAGER must be off, monitor or selftest".

kernel root fpr p4 work entry arguments =
  K.mkdirs "{work}/system";
  K.mkdirs "{work}/src/machine";
  K.copyTree "{fpr}/runtime" "{work}/src/runtime";
  K.copyTree "{fpr}/machine/virt" "{work}/src/machine/virt";
  K.copy "{root}/hal/spectre/actors/atomic.c" "{work}/atomic.c";
  # The program is compiled from where its project is, so its own modules resolve.
  _ = B.inDirectory "{work}/system" [("FPR_PATH",fpr),("LC_ALL","C.UTF-8")] ["{fpr}/fpr","compile","--system=qos-native","--target=rv32",
    "--prelude={fpr}/core/prelude.fpr",entry,"app.s"];
  # One program, no loaded processes: the small-memory sizes of the 8 MiB
  # board (spectre-build.sol smallMemory) leave the most heap here too.
  flags = S.flagsAt "0" march + S.smallMemory + S.words (B.setting "SERVER_CFLAGS" "") + networkMode + managerFlags + lpFlags + admission + reserveFlags + mdnsFlags +
    ["-DNET_TX_BUFFER={B.setting "P4_NET_TX_BUFFER" "131072"}u","-DOS_WATCHER","-DFPR_MSG_PACK=0","-DOS_ARGS=\"{arguments}\"","-I.","-I{p4}","-I{root}/hal/os","-I{root}/hal/net"];
  _ = B.inDirectory work [] (List.concat [[S.cc],flags,unused,["-c","src/machine/virt/hal.c","-o","hal.o"]]);
  inputs = List.concat [["{p4}/start.S","{p4}/trap.c","{p4}/board.c","{p4}/hosted.c","{p4}/wifi.c","{p4}/clock.c","{p4}/entropy.c","{p4}/kernel.c","{root}/hal/net/net.c",
    "{root}/hal/os/os.c","{root}/hal/os/ramfs.c","{root}/hal/os/csprng.c","seed.S","{root}/hal/core/lifecycle.c","system/app.s"],S.units work "system",if managerFlags == [] then [] else ["{p4}/lp/image.S"],
    ["src/machine/virt/ctx.S","src/machine/virt/ctx_fab.c","src/machine/virt/memshim.c"],
    List.map (fn name -> "src/runtime/{name}.c") S.withMod,["hal.o"],if networkMode == [] then ["atomic.c"] else []];
  _ = B.inDirectory work [] (List.concat [[S.cc],flags,["-nostdlib","-Wl,--gc-sections","-T","{p4}/kernel.ld"],inputs,["-lgcc","-o","kernel.elf"]]);
  B.inDirectory work [] [S.objcopy,"-O","binary","kernel.elf","kernel.bin"].

>! (output,entry,arguments,seed) = case args Unit of
      [d,e] -> (d,K.realpath e,"","")
    | [d,e,a] -> (d,K.realpath e,a,"")
    | [d,e,a,s] -> (d,K.realpath e,a,K.realpath s)
    | _ -> error "usage: build-esp32p4.sol NEW_OUTPUT ENTRY.fpr [ARGUMENTS [SEED_DIR]]";
  root = K.qosRoot;
  fpr = K.fpriscRoot root;
  p4 = "{root}/hal/esp32p4";
  wifi = B.setting "P4_WIFI_ENV" "";
  K.check "set P4_WIFI_ENV to a file with WIFI_SSID= and WIFI_PASSWORD= lines: the kernel joins that network" (wifi != "");
  K.check "expected a new build directory" (not (K.pathExists output));
  K.check "an argument holds a double quote or a backslash, which the build cannot pass on" (not (String.contains "\"" arguments) and not (String.contains "\\" arguments));
  K.check "P4_MANAGER requires P4_NETWORK=worker or smp" (managerFlags == [] or networkMode != []);
  K.check "P4_ACCEPT_RESERVE_KIB cannot be used with P4_NETWORK=worker" (reserveFlags == [] or B.setting "P4_NETWORK" "single" != "worker");
  K.check "P4_LP_RESET_SECONDS, P4_LP_LIGHT_PIN, P4_LP_BUTTON_PIN and P4_LP_TRY need P4_MANAGER=monitor" (lpFlags == [] or B.setting "P4_MANAGER" "off" == "monitor");
  K.check "P4_MANAGER=selftest requires P4_NETWORK=worker" (B.setting "P4_MANAGER" "off" != "selftest" or B.setting "P4_NETWORK" "single" == "worker");
  K.mkdirs output;
  work = K.realpath output;
  K.writeText "{work}/wifi_secret.h" "";
  _ = K.command ["/bin/chmod","600","{work}/wifi_secret.h"];
  K.writeText "{work}/wifi_secret.h" (secretHeader wifi);
  K.writeText "{work}/seed.S" (V.seedTable seed);
  loader p4 work >>
  (if managerFlags == [] then Unit else LP.build fpr p4 work False) >>
  kernel root fpr p4 work entry arguments >>
  B.command ["riscv64-unknown-elf-size","{work}/loader.elf","{work}/kernel.elf"] >>
  print "Kernel SHA256 {K.sha256 "{work}/kernel.bin"}".
