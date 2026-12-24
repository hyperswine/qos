# Intent: Run QOS Native test kernels on QEMU virt (rv64 or rv32) and assert their expected output lines.
# Neighbors: tools/native-rt.sol, tools/build-native.sol.

# Run QOS Native test kernels on QEMU virt and check their expected line.
#
#   sol tools/native-fixtures.sol [rv64|rv32] NAME...   from the QOS root, e.g. blockrange disknative
#                                                       (rv64 unless the first argument says rv32)
#
# Each tests/NAME.fpr stands in for system.fpr (`make -C qos native SYSTEM=...`),
# boots with a freshly seeded 8 MiB QLog disk on virtio-blk, and passes when its
# output holds the text of its `#: expect ...` header line and no PANIC or FAILED;
# `#: cflags ...` passes test-only switches (NATIVE_CFLAGS_EXTRA) and
# `#: csrc ...` links test-only C, paths from the root (NATIVE_TEST_SRC). FPRISC_ROOT names the
# FP-RISC checkout (default ../fprisc). Kernels and disks go to a scratch
# directory, each with its own build directory. Prints PASS/FAIL per fixture and
# fails if any did.
B = use "sol/lib/build".
K = use "sdk/sdk".
header key text = pre = "#: {key} ";
  case List.filter (fn l -> String.startsWith pre l) (String.lines text) of
    l :: _ -> String.trim (String.slice l (String.len pre) (String.len l))
  | [] -> "".
# A reopen check reuses only the disk. No actor or file cache survives.
boot spec name want =
  (code,out) = case Proc.pipeline spec of
      Ok (PipelineResult rc _ o _) -> (rc,case Utf8.decode o of Ok s -> s | Err _ -> "")
    | Err why -> (0 - 1,"{why}");
  ok = code == 0 and want != "" and String.contains want out and not (String.contains "PANIC" out) and not (String.contains "FAILED" out);
  _ = print (if ok then "PASS {name}" else "FAIL {name}: exit {code}, expected \"{want}\"\n{String.slice out (Numeric.max 0 (String.len out - 600)) (String.len out)}");
  ok.
runOne root work env xlen name =
  src = "{root}/tests/{name}.fpr";
  text = readPath src;
  want = header "expect" text;
  cflags = header "cflags" text;
  csrc = List.map (fn c -> "{root}/{c}") (String.words (header "csrc" text));
  kernel = "{work}/{name}.elf"; disk = "{work}/{name}.img";
  buildEnv = [("SYSTEM",src),("BUILD","{work}/build-{name}"),("NATIVE_CFLAGS_EXTRA",cflags),("NATIVE_TEST_SRC",String.join " " csrc)] + env;
  build = Proc.runNow (ProcessSpec (K.solCommand root + ["{root}/tools/build-native.sol",kernel,"rv{xlen}"]) "" buildEnv "" 0);
  case build of
    Ok (ProcessResult 0 _ _) ->
      _ = B.runWith env (K.solCommand root + ["{root}/tools/mkdisk.sol",disk,"8"]);
      qemu = ["qemu-system-riscv{xlen}","-accel","tcg,thread=multi","-machine","virt","-smp","2","-m","256M","-nographic","-bios","none",
              "-kernel",kernel,"-drive","file={disk},if=none,format=raw,id=hd0","-device","virtio-blk-device,drive=hd0"];
      stage = ProcessSpec qemu "" [] "" 0;
      spec = PipelineSpec [stage] (PipeBytes (Bytes.empty Unit)) (PipeCapture 4194304) (PipeCapture 1048576) 90000 PipeFail;
      reopen = header "reopen" text;
      if boot spec name want then
        if reopen == "" then True else boot spec "{name} (reopen)" reopen
      else False
  | Ok (ProcessResult code o e) -> _ = print "FAIL {name}: kernel build exit {code}\n{String.slice (o + e) (Numeric.max 0 (String.len (o + e) - 800)) (String.len (o + e))}"; False
  | Err why -> _ = print "FAIL {name}: {why}"; False.

>! root = B.query ["/bin/pwd","-P"];
  _ = (if B.testPath "-f" "{root}/tools/native-fixtures.sol" then Unit else error "run from the QOS root");
  (xlen,names) = case args Unit of
      "rv32" :: rest -> (32,rest)
    | "rv64" :: rest -> (64,rest)
    | rest -> (64,rest);
  _ = (if names == [] then error "usage: sol tools/native-fixtures.sol [rv64|rv32] NAME..." else Unit);
  fprisc = B.setting "FPRISC_ROOT" "{root}/../fprisc";
  env = [("FPRISC_ROOT",fprisc),("FPR_HOME",root),("FPR_PATH",fprisc)];
  work = B.query ["mktemp","-d","/tmp/qos-native-fixtures.XXXXXX"];
  results = List.map (runOne root work env xlen) names;
  failed = List.len (List.filter (fn r -> not r) results);
  _ = B.command ["rm","-rf",work];
  if failed == 0 then print "native fixtures, rv{xlen}: {List.len names} passed" else error "native fixtures, rv{xlen}: {failed} of {List.len names} failed".
