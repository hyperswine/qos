# Intent: Extract C preprocessor ABI macros for the native process image target.
# Neighbors: tools/native-rt.sol, tools/build-process-app.sol.

# Every native kernel and process image is part of the shared plane, so all
# of them carry its handle contract (fprisc runtime/fpr.h).
processFlags = ["-DFPR_PROCESS_HANDLES"].
cellLayoutFlag = case unwrap (Env.get "FPR_COMPACT_CELLS") of
    EnvText "0" -> "-DFPR_LEGACY_CELLS" | _ -> "-DFPR_COMPACT_CELLS".
# the target's compiler flags: rv64 (QEMU virt) or rv32 (virt32, Spectre)
archFlags xlen = if xlen == 32 then ["-march=rv32imac_zicsr_zifencei","-mabi=ilp32"] else ["-march=rv64imafdc_zicsr","-mabi=lp64"].
versionsFor fpr root xlen =
  versionsWith fpr root xlen (["riscv64-unknown-elf-gcc"] + archFlags xlen + processFlags).

versionsWith fpr root xlen flags =
  argv = List.concat [flags, ["-ffixed-x27",cellLayoutFlag,
    "-DFPR_NHARTS=1","-ffreestanding","-dM","-E","-x","c","-include","{fpr}/runtime/fpr.h","-include","{root}/qos/native/shared_boot.h","-"]];
  ProcessResult status out err = unwrap (Proc.runNow (ProcessSpec argv "" [] "" 30000));
  definitions = (if status == 0 then String.lines out else error "ABI preprocessor exited {status}: {err}");
  withMessages (parseInt (value definitions "QOS_MESSAGE_ABI")) (widthed xlen (List.map (value definitions) ["FPR_NATIVE_ABI","FPR_PLANE_ACTORS_ABI","FPR_PLANE_MEMORY_ABI"])).

# ---- Helpers ----

# Read macros after preprocessing with the process image's target ABI.
value definitions name =
  prefix = "#define {name} ";
  case List.filter (String.startsWith prefix) definitions of
    [line] -> raw = String.sub line (String.len prefix) (String.len line);
              digits = (if String.endsWith "u" raw then String.sub raw 0 (String.len raw - 1) else raw);
              if and (digits != "") (List.all (fn c -> and (c >= 48) (c <= 57)) (String.codes digits)) then digits
              else error "target does not define a numeric {name}"
  | _ -> error "missing or duplicate target definition: {name}".
versions fpr root = versionsFor fpr root 64.
# the shape of the messages a process exchanges with the services
withMessages shape versions = case versions of
    native :: rest -> "{parseInt native + 1000 * shape}" :: rest
  | [] -> [].
# The native ABI (struct layouts, the boot block) differs by word size: an
# rv32 image declares it plus 500000000 (loader/process.c QOS_NATIVE_ABI_ID),
# so a kernel refuses an image of the other width before reading its layout.
widthed xlen versions = case versions of
    native :: rest -> (if xlen == 32 then "{parseInt native + 500000000}" else native) :: rest
  | [] -> [].
