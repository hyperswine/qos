# Intent: Build Main and all desktop apps, writing each app to the disk image under /apps/<Name>.qa.
# Owns: end-to-end Main Profile host + desktop app + disk assembly.
# Neighbors: tools/desktop-apps.sol, tools/desktop-disk.sol, programs/main.fpr.

# Build Main and every desktop app; add each app to the disk as /apps/<Name>.qa.
# An existing disk keeps its user files; its apps are replaced.

K = use "sdk/sdk".
J = use "lib/json".
CLI = use "sol/lib/cli".

profileBuild argv =
  parsed = K.need (CLI.parse options argv);
  _ = K.check "unexpected profile operands" (CLI.operands parsed == []);
  root = K.realpath (CLI.valueOr "." "root" parsed);
  fpr = K.realpath (CLI.valueOr (setting "FPRISC_ROOT" (if K.isFile "{root}/fprisc.path" then String.trim (K.readText "{root}/fprisc.path") else "{root}/../fprisc")) "fprisc" parsed);
  output = CLI.valueOr "{root}/build/profiles/Main" "output" parsed;
  _ = K.mkdirs output;
  out = K.realpath output;
  arch = CLI.valueOr "" "arch" parsed; cc = CLI.valueOr "" "cc" parsed;
  _ = K.check "expected a64, x64 or rv64" (List.has arch ["","a64","x64","rv64"]);
  _ = K.check "--cc requires --arch=rv64" (cc == "" or arch == "rv64");
  env = [("FPRISC_ROOT",fpr),("FPR_HOME",root),("FPR_PATH","{root}/programs:{fpr}"),("FPR_FOREIGN","{root}/core/foreign.fpr"),("XDG_CACHE_HOME","{out}/cache")];
  lines = List.filter (fn line -> line != "" and not (String.startsWith "#" line)) (List.map String.trim (String.lines (K.readText "{root}/profiles/Main.toml")));
  source = K.need (J.parse (field lines "entry") |>? J.text);
  _ = K.check "Main source is missing; run git submodule update --init" (K.isFile "{root}/{source}");
  runner = K.solCommand root;
  buildEnv = (if arch == "" then [] else [("APP_HOST",arch)]) + (if cc == "" then [] else [("QOS_RV64_CC",cc)]) + env;
  _ = execute root env ["make","-s","fpr"];
  # every desktop app on its own (desktop/<Name>), then each added to the
  # disk as the file /apps/<Name>.qa (docs/2026-11-27-APPS-AS-FILES.md)
  _ = execute root buildEnv (runner + ["{root}/tools/desktop-apps.sol","build","{out}/apps"]);
  _ = execute root buildEnv (runner + ["{root}/tools/build-checkout-app.sol","app",source,"{out}/main.qa","{out}/shell-build",""]);
  disk = "{out}/Main.disk";
  _ = execute root env (runner + ["{root}/tools/desktop-apps.sol","disk",disk,"{out}/apps","32"]);
  _ = K.writeText "{out}/.target" "{if arch == "" then "host" else arch}:{cc}\n";
  _ = print "Main Profile: {out}/main.qa";
  if CLI.flag "run" parsed then
    _ = K.check "cross-built profiles cannot run on this host" (arch == "" or arch == (if K.command ["uname","-m"] == "riscv64" then "rv64" else "a64"));
    _ = execute root env (runner + ["{root}/tools/build-host.sol","gl"]);
    compiler = if CLI.flag "compiler" parsed and not (CLI.flag "no-compiler" parsed) then [startCompiler root fpr out env runner] else [];
    _ = execute out (("FPR_DISK",disk)::env) ["{root}/qos/qosp-gl","--yes","{out}/main.qa"];
    _ = List.map (fn job -> Proc.cancel job) compiler;
    Unit
  else Unit.

# ---- Helpers ----

options = List.map (fn k -> CLI.Option k "" CLI.One) ["root","fprisc","output","arch","cc"] +
  List.map (fn k -> CLI.Option k "" CLI.Switch) ["force","run","compiler","no-compiler"].

setting name fallback = case K.need (Env.get name) of EnvText s -> if s == "" then fallback else s | EnvMissing -> fallback.
execute root env argv = status = K.need (Proc.streamNow (ProcessSpec argv root env "" 0));
  if status == 0 then Unit else Script.abort status.
field lines key = case List.filter (fn line -> String.startsWith "{key} = " line) lines of
    [line] -> String.trim (String.sub line (String.len key+3) (String.len line - String.len key - 3))
  | _ -> error "profile needs one {key} field".

# The Editor builds through the compiler daemon (tools/fprd/QosFprd.hs) on the
# socket qosp's Sys.compile uses; built here once, stopped when qosp exits.
startCompiler root fpr out env runner =
  daemon = "{out}/qos-fprd";
  _ = (if K.isFile daemon then Unit else execute root env (runner + ["{root}/tools/fprd/build.sol",daemon,fpr]));
  sock = setting "FPRD_SOCK" "/tmp/fprd.sock";
  spec = ProcessSpec [daemon,"daemon","--socket",sock,"--work","{out}/fprd"] root (if K.envText "SOL" == "" then env else ("SOL", K.envText "SOL") :: env) "" 0;
  K.need (Proc.start (PipelineSpec [spec] (PipeBytes (Bytes.empty Unit)) PipeDiscard PipeOutputInherit 0 PipeFail)).

>! profileBuild (args Unit).
