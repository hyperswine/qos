# Intent: Top-level CLI entrypoint for building and packaging the Raspberry Pi 4B compiler SDK.
# Neighbors: tools/pi4/compiler-sdk-build.sol, tools/pi4/compiler-sdk-package.sol.

CLI = use "sol/lib/cli".
J = use "../lib/json".
options = List.map (fn name -> CLI.Option name "" CLI.One)
  ["qos","fprisc","compiler","compiler-kind","sol","daemon","qos-revision","fprisc-revision","output","max-compressed-mib"].
package parsed =
  opt name fallback = CLI.valueOr fallback name parsed;
  arch = query ["uname","-m"];
  _ = (if and (query ["uname","-s"] == "Linux") (List.has arch ["arm64","aarch64"]) then Unit else error "build on native AArch64 Linux");
  fpr = query ["realpath",required parsed "fprisc"];
  qos = query ["realpath",opt "qos" "."];
  compiler = query ["realpath",required parsed "compiler"];
  output = query ["realpath","-m",required parsed "output"];
  kind = opt "compiler-kind" "full";
  _ = (if List.has kind ["full","editor"] then Unit else error "expected full or editor compiler");
  provided = opt "sol" "";
  separate = if provided != "" then query ["realpath",provided] else if kind == "editor" then query ["which","sol"] else "";
  # Preserve the sol argv[0] name when bootstrapping a multi-call compiler.
  bootstrap = if provided != "" then [provided] else if separate != "" then [separate] else [compiler,"sol"];
  # the native compiler daemon (tools/fprd/QosFprd.hs)
  daemon = (if opt "daemon" "" == "" then "" else query ["realpath",opt "daemon" ""]);
  glibc = query ["getconf","GNU_LIBC_VERSION"];
  limit = opt "max-compressed-mib" "40";
  _ = parseInt limit;
  parent = query ["dirname",output];
  _ = query ["mkdir","-p",parent];
  work = query ["mktemp","-d","{parent}/.qos-sdk-XXXXXXXX"];
  env = [("FPR_HOME",fpr),("XDG_STATE_HOME","{work}/state"),("XDG_CACHE_HOME","{work}/cache")];
  argv = List.concat [bootstrap,["{qos}/tools/pi4/compiler-sdk-build.sol",qos,fpr,compiler,separate,kind,
    opt "qos-revision" "",opt "fprisc-revision" "",work,output,work,limit,daemon,arch,glibc],bootstrap];
  result = Proc.streamNow (ProcessSpec argv "" env "" 0);
  _ = query ["rm","-rf",work];
  case result of Ok 0 -> Unit | failed -> error "SDK build failed: {failed}".

# ---- Helpers ----

query argv =
  ProcessResult status out err = unwrap (Proc.runNow (ProcessSpec argv "" [] "" 0));
  if status == 0 then String.trim out else error "command failed: {argv}: {err}".
required parsed key = value = CLI.valueOr "" key parsed;
  if value == "" then error "missing --{key}" else value.

>! parsed = unwrap (CLI.parse options (args Unit));
  if CLI.operands parsed != [] then error "unexpected positional arguments" else package parsed.
