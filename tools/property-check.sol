# Intent: Run a seeded suite and retain its failure and replay instructions.
# Run from the QOS root. Projects under test are disposable copies, so this
# never writes into an extracted app checkout.
B = use "sol/lib/build".
K = use "sdk/sdk".

usage = "usage: sol tools/property-check.sol (host | system SDK_PREFIX | terminal SDK_PREFIX TERMINAL_DIR) [--seed N --cases N]".
options rest fallback = case rest of
    [] -> (1984,fallback)
  | ["--seed",s,"--cases",c] -> (parseInt s,parseInt c)
  | _ -> error usage.
hostSpec seed cases =
  root = B.query ["/bin/pwd","-P"];
  fpr = B.setting "FPRISC_ROOT" "{root}/../fprisc";
  paths = "{root}:{root}/programs:{root}/sdk:{root}/sdk/portable:{fpr}";
  ProcessSpec ["{fpr}/fpr","run","tests/properties/host.fpr","--seed","{seed}","--cases","{cases}"]
    root [("FPR_HOME",fpr),("FPR_PATH",paths)] "" 300000.
sdkSpec sdk source seed cases =
  work = tempDir "qos-property";
  _ = if source == "" then
        files = List.filter (fn name -> name == "qos.toml" or name == "tests/main.fpr"
          or (not (String.contains "/" name) and String.endsWith ".fpr" name)) (K.files "tests/sdk-system");
        _ = List.map (fn name -> K.copy "tests/sdk-system/{name}" "{work}/project/{name}") files;
        Unit
      else
        _ = K.copy "{source}/qos.toml" "{work}/project/qos.toml";
        _ = K.copyTree "{source}/src" "{work}/project/src";
        K.copy "tests/sdk-apps/terminal.fpr" "{work}/project/tests/main.fpr";
  ProcessSpec ["{sdk}/bin/qos","test","{work}/project","--seed","{seed}","--cases","{cases}"] "" [] "" 300000.

>! (label,sdk,source,config) = case args Unit of
      "host" :: rest -> ("host","","",options rest 1000)
    | "system" :: prefix :: rest -> ("system",prefix,"",options rest 32)
    | "terminal" :: prefix :: repo :: rest -> ("terminal",prefix,repo,options rest 128)
    | _ -> error usage;
  (seed,cases) = config;
  _ = K.check usage (seed >= 1 and seed <= 2147483646 and cases >= 1 and cases <= 100000);
  spec = if label == "host" then hostSpec seed cases else sdkSpec sdk source seed cases;
  header = "{label} properties --seed {seed} --cases {cases}";
  _ = print header;
  (rc,report) = case Proc.runNow spec of
      Err why -> (1,why)
    | Ok (ProcessResult code out err) -> (code,"{out}{err}");
  _ = print report;
  if rc == 0 then Unit else
    dest = "build/properties/{label}-{seed}-{cases}.log";
    _ = K.mkdirs "build/properties";
    _ = K.writeText dest "{header}\n{report}\n";
    _ = print "Failure saved in {dest}";
    Script.exit 1.
