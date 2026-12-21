# Installed SDK test. The contributor checkout builds only the QEMU kernel
# and its disposable QLog volume. Both app builds use the installed command.
#   FPRISC_ROOT=... fpr sol tools/sdk-counter-check.sol SDK_PREFIX
ABI = use "native-abi".
K = use "sdk/sdk".

execute env argv =
  status = K.need (Proc.streamNow (ProcessSpec argv "" env "" 300000));
  K.check "command failed ({status}): {argv}" (status == 0).

awaitSave : unsafe String -> Int -> Unit .
awaitSave log attempts =
  if attempts <= 0 then error "no save before restart: {log}"
  else if K.isFile log and String.contains "counter: recovered=0 saved=1 denied=yes" (K.command ["/bin/cat", log]) then Unit
  else (_ = sleepMs 50; awaitSave log (attempts - 1)).

portable : unsafe String -> String -> Unit .
portable qos work =
  argv = [qos,"run","--disk","{work}/portable.disk"];
  log = "{work}/first.log";
  stage = ProcessSpec argv work [] "" 0;
  job = K.need (Proc.start (PipelineSpec [stage] (PipeBytes (Bytes.empty Unit)) (PipeFileNew log) PipeOutputInherit 20000 PipeFail));
  _ = sleepMs 150;
  (done,pending) = Proc.poll job;
  active = if K.need done then error "early exit: {Proc.wait pending}" else pending;
  _ = awaitSave log 200;
  (ended,live) = Proc.poll active;
  _ = K.check "counter exited before kill" (not (K.need ended));
  _ = K.need (Proc.cancel live);
  ProcessResult rc out err = K.need (Proc.runNow (ProcessSpec argv work [] "" 20000));
  _ = K.check "Portable restart failed: {out} {err}" (rc == 0 and String.contains "counter: recovered=1 saved=2 denied=yes" out);
  print "PASS Portable kill, recovery and denied write".

native root work app =
  kernel = "{work}/counter.elf";
  disk = "{work}/native.img";
  env = [("NATIVE_CFLAGS_EXTRA",String.join " " ABI.processFlags),("SYSTEM","{root}/tests/nativecounter.fpr"),("BUILD","{work}/build-native"),
    ("HARTS","1"),("QOS_BOARD","virt32"),("XLEN","32"),("FPR_HOME",root),("FPR_PATH",K.fpriscRoot root)];
  _ = execute env (K.solCommand root + ["{root}/tools/build-native.sol",kernel,"rv32"]);
  _ = execute env (K.solCommand root + ["{root}/tools/mkdisk.sol",disk,"8",app]);
  cmd = ["qemu-system-riscv32","-machine","virt","-smp","1","-m","256M","-nographic","-bios","none","-kernel",kernel,
    "-drive","file={disk},if=none,format=raw,id=hd0","-device","virtio-blk-device,drive=hd0"];
  ProcessResult rc out err = K.need (Proc.runNow (ProcessSpec cmd work [] "" 90000));
  _ = K.check "RV32 failure: {out} {err}" (rc == 0 and String.contains "nativecounter:" out and String.contains "HOLDS" out and not (String.contains "PANIC" out));
  print "PASS RV32 kernel {K.sha256 kernel}\n{out}".

>! root = K.qosRoot;
  prefix = case args Unit of [sdk] -> K.realpath sdk | _ -> error "usage: sol tools/sdk-counter-check.sol SDK_PREFIX";
  qos = "{prefix}/bin/qos";
  work = K.trimEnd (K.command ["/usr/bin/mktemp","-d","/tmp/qos-sdk-counter.XXXXXX"]);
  _ = print "Counter workspace {work}";
  _ = List.map (fn n -> K.copy "{root}/tests/sdk-counter/{n}" "{work}/{n}") ["qos.toml","main.fpr"];
  _ = print (K.commandIn work [qos,"build"]);
  host = "{work}/build/counter.qa";
  sha = K.sha256 host;
  _ = print (K.commandIn work [qos,"build","--target","riscv32-qos","--board","tangnano20k"]);
  app = "{work}/build/riscv32-qos/tangnano20k/counter.qa";
  _ = K.check "cross-build changed Portable output" (K.sha256 host == sha);
  _ = print "Portable {sha} RV32 {K.sha256 app}";
  _ = portable qos work;
  _ = native root work app;
  _ = K.command ["/bin/rm","-rf",work];
  print "PASS installed counter".
