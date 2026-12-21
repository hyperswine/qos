# Build the SDK's single-hart process runtime once, leaving application
# symbols unresolved until the two final links in tools/qos/rv32.fpr.
K = use "sdk".
J = use "../lib/json".
RT = use "../native-rt".
ABI = use "../native-abi".

isa = "rv32imc_zicsr_zifencei".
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
  target = "{sdk}/rv32";
  work = K.trimEnd (K.command ["/usr/bin/mktemp","-d","/tmp/qos-stage-rv32.XXXXXX"]);
  _ = K.check "unset QOS_BOARD before staging RV32" (RT.board 32 == "virt32");
  _ = K.mkdirs target;
  _ = bundleTool bin target "as" mac;
  _ = bundleTool bin target "ld" mac;
  # The resident launch slot snapshots the final 32 KiB of IMAGE.
  # The SDK script places initialized writable data last, before BSS.
  _ = K.writeText "{target}/link-app.ld" (K.readText "{fpr}/machine/virt/link-app.ld" + "\nASSERT(SIZEOF(.data) <= 32768, \"RV32 initialized data exceeds snapshot\")\n");
  _ = RT.prepare [("FPR_HOME",fpr)] [compiler,"sol"] fpr root "{root}/hal" work 32;
  flags = ["{bin}/riscv64-unknown-elf-gcc","-march={isa}","-mabi=ilp32"] + ABI.processFlags;
  _ = K.copy (K.trimEnd (K.command (flags + ["-print-libgcc-file-name"]))) "{target}/libgcc.a";
  # Spectre-MPU allows A only in the bottom 512 KiB of SDRAM. Loaded
  # processes live in the heap above it. Use the single-hart IRQ shim.
  sources = RT.rtProcessAppSources fpr root "{root}/hal" work 32 (K.lines (K.readText "{work}/board-virt32/sources.txt"));
  runtime = List.map (fn src -> if src == "{fpr}/machine/virt/hal.c" then "{root}/qos/native/process_hal.c" else src) sources;
  _ = K.commandIn root (List.concat [flags,[ABI.cellLayoutFlag,"-DQOS_PROCESS_HOST_IO","-mcmodel=medany","-ffixed-x27","-DFPR_NHARTS=1",
    "-ffreestanding","-nostdlib","-nostartfiles","-Os","-r","-ffunction-sections","-fdata-sections",
    "-DFPR_BUDDY_MIN=4096","-DFPR_STACK_SZ=16376","-DFPR_SLAB_SZ=32760","-DFPR_SLAB_MIN=4088","-DFPR_MSG_SLAB_SZ=16376",
    "-I{fpr}/runtime","-I{fpr}/machine/virt","{root}/hal/spectre/actors/atomic.c"],
    runtime,["-o","{target}/runtime.o"]]);
  _ = K.command ["/bin/rm","-rf",work];
  versions = ABI.versionsWith fpr root 32 flags;
  message = K.defineOf "QOS_MESSAGE_ABI" (K.readText "{root}/qos/native/shared_boot.h");
  _ = K.writeText "{target}/abi.txt" (String.join "\n" (versions + [message,isa]) + "\n");
  files = List.map (fn n -> (n,K.sha256 "{target}/{n}")) (K.files target);
  [("rv32Files",J.JObj (List.map (fn p -> (n,h) = p; (n,J.JStr h)) files)),
   ("rv32Sha256",J.JStr (K.platformDigest files))].
