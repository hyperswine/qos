# From the QOS root with FPR_HOME set to the FP-RISC checkout:
# ../fprisc/fpr sol tests/turn-admission/run.sol
A = use "../../tools/turn-admission".
J = use "../../tools/lib/json".
K = use "../../tools/sdk/sdk".
invoke env argv =
  ProcessResult status out err = unwrap (Proc.runNow (ProcessSpec argv "" env "" 180000));
  if status == 0 then out else error "{argv}: {out}{err}".
>! root = K.realpath ".";
  fp = K.realpath (case unwrap (Env.get "FPR_HOME") of EnvText value -> value | EnvMissing -> "../fprisc");
  work = tempDir "qos-turn";
  sample = "{root}/tests/turn-admission";
  tool = "{fp}/fpr";
  manifest = "{fp}/tests/wcet/manifests/rv32imac-54mhz.json";
  env = [("FPR_HOME",fp)];
  _ = K.writeText "{work}/counter.fpr" (K.readText "{sample}/counter.fpr" + "\nmain = turn 10 23.\n") >>
      invoke env [tool,"wcet","--target-manifest={manifest}","--function=turn","--json={work}/report.json","{work}/counter.fpr"] >>
      print (invoke env [tool,"sol","{sample}/check.sol","{work}/report.json"]) >>
      K.writeText "{work}/dispatch.fpr" (K.readText "{sample}/counter.fpr" + "\n" + K.readText "{sample}/dispatch.fpr");
  _ = K.writeText "{work}/stall.c" ("#define UNBOUNDED_SERVICE 1\n" + K.readText "{sample}/slots.c");
  wcet = fn src json flags -> [tool,"wcet"] + flags + ["--target-manifest={manifest}","--function=dispatch,roundBoth","--with={src}","--json={json}","{work}/dispatch.fpr"];
  _ = invoke env (wcet "{sample}/slots.c" "{work}/slots.json" ["--image={work}/slots.elf"]);
  report = unwrap (J.parse (K.readText "{work}/slots.json"));
  # Changing the linked payload requires reviewing and renewing its identity.
  image = "39ef2a0ec919f71931d790c5a0a43d3c7978227477ac92e494eb8323cc07bb97";
  model = "bdb25f5c0e9a749516b04e9a63ae8dfea038ab2b308410346da641541458eb72";
  _ = case A.closedRound report image model 54000000 2700 of
      A.Fits single both reserved ->
        _ = K.check "one-cycle deadline miss accepted" (A.closedRound report image model 54000000 (both - 1) == A.Refuse "deadline exceeded");
        print "closed RV32 image {image}: dispatch {single}, round {both} cycles, slots {reserved} bytes"
    | A.Refuse why -> error why;
  _ = invoke env ["qemu-system-riscv32","-M","virt","-bios","none","-nographic","-kernel","{work}/slots.elf"];
  ProcessResult bad stdout stderr = unwrap (Proc.runNow (ProcessSpec (wcet "{work}/stall.c" "{work}/stall.json" []) "" env "" 30000));
  _ = K.check "unbounded C control: {stdout}{stderr}" (bad == 4);
  stalled = unwrap (J.parse (K.readText "{work}/stall.json"));
  _ = K.check "stalled service admitted" (A.closedRound stalled (A.text "image_blake3" stalled) model 54000000 2700 == A.Refuse "unproved application path") >>
      print "QEMU overlap and unbounded service checks passed";
  buildEnv = [("FPR_HOME",root),("FPRISC_ROOT",fp),("FPR_PATH","{root}/programs:{fp}")];
  _ = invoke buildEnv [tool,"sol","tools/build-checkout-app.sol","app","{sample}/portable.fpr","{work}/turn.qa","{work}/build","8","QA_ID=counter","QA_NAME=counter","QA_VERSION=1"];
  output = invoke [("FPR_HARTS","1")] ["./qos/qosp","--yes","{work}/turn.qa"];
  K.check output (String.contains "counter: 10 -1 33 255" output) >>
  print "QOS Portable counter passed".
