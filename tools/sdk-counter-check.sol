# Intent: Accept a staged SDK: one project, built and run on every target by `qos` alone.
# Contract: `sol tools/sdk-counter-check.sol SDK_PREFIX [TARGET...]`; exits nonzero at the first failure.
# Neighbors: tests/sdk-counter, tools/stage-portable-sdk.sol, tools/qos/riscv.fpr.

# Copies tests/sdk-counter to a new folder outside the checkout and, for each
# target (default: all three), builds it and runs it twice from one disk. The
# first run is killed once it has saved; the second must recover the value.
# The app also tries a write it has no grant for. QEMU must be on PATH for the
# RISC-V targets; the checkout supplies only the project and this script.
K = use "sdk/sdk".
all = ["qos-portable","riscv32-qos","riscv64-qos"].

contents path = if K.isFile path then K.command ["/bin/cat",path] else "".
await : unsafe String -> String -> Int -> Unit .
await log want tries =
  if String.contains want (contents log) then Unit
  else if tries <= 0 then error "no \"{want}\" in time:\n{contents log}"
  else (_ = sleepMs 100; await log want (tries - 1)).

twice : unsafe String -> String -> List String -> Unit .
twice work target argv =
  log = "{work}/first-{target}.log";
  stage = ProcessSpec argv work [] "" 0;
  job = K.need (Proc.start (PipelineSpec [stage] (PipeBytes (Bytes.empty Unit)) (PipeFileNew log) PipeOutputInherit 120000 PipeFail));
  _ = await log "counter: recovered=0 saved=1 denied=yes" 900;
  _ = K.need (Proc.cancel job);
  ProcessResult rc out err = K.need (Proc.runNow (ProcessSpec argv work [] "" 120000));
  _ = K.check "{target} second run ({rc}): {out} {err}" (rc == 0 and String.contains "counter: recovered=1 saved=2 denied=yes" out and not (String.contains "PANIC" out));
  print "PASS {target}: built, killed after a save, recovered, denied a write".

one : unsafe String -> String -> String -> Unit .
one qos work target =
  native = target != "qos-portable";
  chosen = if native then ["--target",target] else [];
  _ = print (K.commandIn work ([qos,"build"] + chosen));
  twice work target ([qos,"run"] + chosen + ["--disk","{work}/{target}.disk"]).

>! root = K.qosRoot;
  (prefix,targets) = case args Unit of
      sdk :: rest -> (K.realpath sdk,if rest == [] then all else rest)
    | _ -> error "usage: sol tools/sdk-counter-check.sol SDK_PREFIX [TARGET...]";
  _ = List.map (fn t -> K.check "unknown target {t}" (List.has t all)) targets;
  work = K.trimEnd (K.command ["/usr/bin/mktemp","-d","/tmp/qos-sdk-counter.XXXXXX"]);
  _ = List.map (fn n -> K.copy "{root}/tests/sdk-counter/{n}" "{work}/{n}") ["qos.toml","main.fpr"];
  _ = List.map (one "{prefix}/bin/qos" work) targets;
  _ = K.command ["/bin/rm","-rf",work];
  print "SDK counter: {List.len targets} targets passed".
