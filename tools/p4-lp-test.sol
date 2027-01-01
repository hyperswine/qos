# Run the LP policy under RV32 QEMU without a board or Wi-Fi settings.
K = use "sdk/sdk".
LP = use "../hal/esp32p4/lp/build".
>! root = K.qosRoot;
  path = case args Unit of [d] -> d | _ -> error "usage: p4-lp-test.sol NEW_DIR";
  K.check "expected a new build directory" (not (K.pathExists path));
  K.mkdirs path;
  work = K.realpath path;
  _ = LP.build (K.fpriscRoot root) "{root}/hal/esp32p4" work True;
  stage = ProcessSpec ["qemu-system-riscv32","-machine","virt","-bios","none","-nographic","-kernel","{work}/lp/manager.elf"] "" [] "" 0;
  spec = PipelineSpec [stage] (PipeBytes (Bytes.empty Unit)) (PipeCapture 4096) (PipeCapture 4096) 20000 PipeFail;
  case Proc.pipeline spec of
    Ok (PipelineResult 0 _ _ _) -> print "LP watchdog and telemetry: 20000 samples PASS"
  | Ok (PipelineResult code _ _ _) -> error "LP regression exited {code}"
  | Err why -> error "LP regression failed: {why}".
