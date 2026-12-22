# What an installed SDK needs for riscv32-qos and riscv64-qos: one GNU
# assembler and linker for both, and for each word size the process runtime,
# libgcc, the link script, the ABI record and the QEMU kernel that
# `qos run --target` boots. tools/qos/riscv.fpr reads this layout:
#
#   riscv/as riscv/ld                        both word sizes
#   riscv/32/{runtime.o,libgcc.a,link-app.ld,abi.txt,run.elf}   and riscv/64/
#
# The runtime is linked once here, leaving the application's symbols
# unresolved until qos build's two final links.
K = use "sdk".
J = use "../lib/json".
RT = use "../native-rt".
ABI = use "../native-abi".

sizes = [32,64].
# RV32 leaves out A: Spectre-MPU allows it only in the bottom 512 KiB of
# SDRAM and processes live above that, so they use a one-hart IRQ shim.
isa xlen = if xlen == 32 then "rv32imc_zicsr_zifencei" else "rv64imafdc_zicsr_zifencei".
abi xlen = if xlen == 32 then "ilp32" else "lp64".
# GNU binutils installed by Homebrew may use a non-system gettext library.
# Keep the development SDK relocatable without Homebrew on the build host.
bundleTool bin target name mac =
  dest = "{target}/{name}";
  _ = K.copy "{bin}/riscv64-unknown-elf-{name}" dest;
  if not mac then Unit else
  deps = List.map (fn line -> case String.words (String.trim line) of p :: _ -> p | _ -> error "bad otool output")
    (List.drop 1 (K.lines (K.command ["/usr/bin/otool","-L",dest])));
  extra = List.filter (fn p -> not (String.startsWith "/usr/lib/" p or String.startsWith "/System/" p)) deps;
  case extra of
    [] -> Unit
  | [lib] ->
    _ = K.check "unexpected dynamic dependency {lib}" (String.startsWith "libintl." (K.baseName lib));
    _ = if K.isFile "{target}/libintl.dylib" then K.check "binutils require different gettext libraries" (K.sha256 lib == K.sha256 "{target}/libintl.dylib") else K.copy lib "{target}/libintl.dylib";
    _ = K.command ["/usr/bin/install_name_tool","-change",lib,"@loader_path/libintl.dylib",dest];
    _ = K.command ["/usr/bin/codesign","--force","-s","-",dest];
    Unit
  | _ -> error "use self-contained RISC-V binutils".

stage root sdk fpr compiler bin mac =
  target = "{sdk}/riscv";
  _ = K.check "unset QOS_BOARD before staging RISC-V" (RT.board 32 == "virt32" and RT.board 64 == "virt");
  _ = K.mkdirs target;
  _ = bundleTool bin target "as" mac;
  _ = bundleTool bin target "ld" mac;
  _ = List.map (size root fpr compiler bin target) sizes;
  files = List.map (fn n -> (n,K.sha256 "{target}/{n}")) (K.files target);
  [("riscvFiles",J.JObj (List.map (fn p -> (n,h) = p; (n,J.JStr h)) files)),
   ("riscvSha256",J.JStr (K.platformDigest files))].

# ---- Helpers ----

size root fpr compiler bin target xlen =
  dest = "{target}/{xlen}";
  _ = K.mkdirs dest;
  work = K.trimEnd (K.command ["/usr/bin/mktemp","-d","/tmp/qos-stage-riscv.XXXXXX"]);
  # The resident launch slot snapshots the final 32 KiB of an RV32 IMAGE.
  # The script places initialized writable data last, before BSS.
  limit = if xlen == 32 then "\nASSERT(SIZEOF(.data) <= 32768, \"RV32 initialized data exceeds snapshot\")\n" else "";
  _ = K.writeText "{dest}/link-app.ld" (K.readText "{fpr}/machine/virt/link-app.ld" + limit);
  _ = RT.prepare [("FPR_HOME",fpr)] [compiler,"sol"] fpr root "{root}/hal" work xlen;
  gcc = ["{bin}/riscv64-unknown-elf-gcc","-march={isa xlen}","-mabi={abi xlen}"];
  _ = K.copy (K.trimEnd (K.command (gcc + ["-print-libgcc-file-name"]))) "{dest}/libgcc.a";
  sources = RT.rtProcessAppSources fpr root "{root}/hal" work xlen (K.lines (K.readText "{work}/board-{RT.board xlen}/sources.txt"));
  # The console and clock come from the kernel (qos/native/process_hal.c). On
  # RV64 the clock is a raw unit of its own: put its hal_mtime aside too.
  clint = "{work}/virt-clint.s";
  _ = if not (List.has clint sources) then Unit else
      _ = K.command (gcc + ["-c",clint,"-o","{work}/clint.o"]);
      _ = K.command ["{bin}/riscv64-unknown-elf-objcopy","--redefine-sym","hal_mtime=unused_virt_mtime","{work}/clint.o"];
      Unit;
  runtime = List.map (fn src -> if src == "{fpr}/machine/virt/hal.c" then "{root}/qos/native/process_hal.c"
      else if src == clint then "{work}/clint.o" else src) sources;
  # An 8 MiB board sets the RV32 block sizes; the shim stands in for A.
  small = if xlen == 32 then ["-DFPR_BUDDY_MIN=4096","-DFPR_STACK_SZ=16376","-DFPR_SLAB_SZ=32760","-DFPR_SLAB_MIN=4088","-DFPR_MSG_SLAB_SZ=16376",
    "{root}/hal/spectre/actors/atomic.c"] else [];
  _ = K.commandIn root (List.concat [gcc,ABI.processFlags,[ABI.cellLayoutFlag,"-DQOS_PROCESS_HOST_IO","-mcmodel=medany","-ffixed-x27","-DFPR_NHARTS=1",
    "-ffreestanding","-nostdlib","-nostartfiles","-Os","-r","-ffunction-sections","-fdata-sections",
    "-I{fpr}/runtime","-I{fpr}/machine/virt"],small,runtime,["-o","{dest}/runtime.o"]]);
  _ = kernel root fpr compiler bin "{work}/kernel" "{dest}/run.elf" xlen;
  _ = K.command ["/bin/rm","-rf",work];
  versions = ABI.versionsWith fpr root xlen (gcc + ABI.processFlags);
  message = K.defineOf "QOS_MESSAGE_ABI" (K.readText "{root}/qos/native/shared_boot.h");
  K.writeText "{dest}/abi.txt" (String.join "\n" (versions + [message,isa xlen]) + "\n").

# programs/apprunner.fpr for QEMU virt, one hart, without its symbols
kernel root fpr compiler bin build elf xlen =
  _ = K.commandIn root ["/usr/bin/env","FPRISC_ROOT={fpr}","FPR_HOME={root}","FPR_PATH={fpr}","PATH={bin}:/usr/bin:/bin","SYSTEM={root}/programs/apprunner.fpr",
    "BUILD={build}","HARTS=1",compiler,"sol","{root}/tools/build-native.sol",elf,"rv{xlen}"];
  K.command ["{bin}/riscv64-unknown-elf-strip",elf].
