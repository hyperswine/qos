# Intent: Run QOS Portable test programs on the headless host and assert their `#: expect` line.
# Contract: `sol tools/hosted-fixtures.sol NAME...`; needs qos/qosp (tools/build-host.sol plain).
# Prints PASS or FAIL for each tests/NAME.fpr, and fails if any did.
# Neighbors: tools/native-fixtures.sol (the same for QOS Native), tools/corpus-check.sol
# (compiles every test and runs none), .github/workflows/ci.yml.

# The builds run concurrently. Run each program on one hart and bound
# its lifetime. A #: fprd fixture owns a private compiler and socket.
B = use "sol/lib/build".
K = use "sdk/sdk".

header key text = pre = "#: {key} ";
  case List.filter (fn l -> String.startsWith pre l) (String.lines text) of
    l :: _ -> String.trim (String.slice l (String.len pre) (String.len l))
  | [] -> "".
decoded bytes = case Utf8.decode bytes of Ok s -> s | Err _ -> "(output is not UTF-8)".
ending n text = String.slice text (Numeric.max 0 (String.len text - n)) (String.len text).

# one job: its archive and build directory are its own under work
start root work env name =
  argv = K.solCommand root + ["{root}/tools/build-checkout-app.sol","app","{root}/tests/{name}.fpr","{work}/{name}.qa","{work}/{name}","8"];
  spec = ProcessSpec argv root env "" 0;
  (name, K.need (Proc.start (PipelineSpec [spec] (PipeBytes (Bytes.empty Unit)) (PipeCapture 16777216) (PipeCapture 16777216) 0 PipeFail))).
built row =
  (name, job) = row;
  (status, log) = case K.need (Proc.wait job) of PipelineResult code _ out err -> (code, decoded out + String.join "" (List.map decoded err));
  (name, status, log).

awaitCompiler : String -> (tries : Int | measure tries) -> Bool .
awaitCompiler ready tries =
  if K.isFile ready then True else if tries <= 0 then False
  else (_ = sleepMs 50; awaitCompiler ready (tries - 1)).

# A failing fixture must not leave a compiler serving subsequent runs.
withCompiler root work env argv =
  home = B.query ["mktemp","-d","/tmp/qos-fprd.XXXXXXXX"];
  socket = "{home}/sock";
  ready = "{home}/ready";
  daemon = "{work}/qos-fprd";
  _ = B.command (K.solCommand root + ["{root}/tools/fprd/build.sol",daemon,B.setting "FPRISC_ROOT" "{root}/../fprisc"]);
  server = ProcessSpec [daemon,"daemon","--socket",socket,"--work","{work}/compiler"] root (("QOSP_READY_FILE",ready)::env) "" 0;
  job = K.need (Proc.start (PipelineSpec [server] (PipeBytes (Bytes.empty Unit)) PipeDiscard PipeOutputInherit 360000 PipeFail));
  result = if awaitCompiler ready 200 then Proc.runNow (ProcessSpec argv root (("FPRD_SOCK",socket)::env) "" 300000)
           else Ok (ProcessResult 1 "" "private compiler did not become ready");
  _ = Proc.cancel job;
  _ = B.command ["rm","-rf",home];
  result.

runOne root work env row =
  (name, status, log) = row;
  want = header "expect" (readPath "{root}/tests/{name}.fpr");
  if status != 0 then (_ = print "FAIL {name}: build exit {status}\n{ending 2000 log}"; False) else
  # no port is opened, and the host answers its own questions
  argv = ["{root}/qos/qosp","--yes","{work}/{name}.qa"];
  private = [("FPR_HARTS","1"),("FPR_PORT","0"),("FPR_DISK","")] + env;
  compiler = List.has "#: fprd" (String.lines (readPath "{root}/tests/{name}.fpr"));
  result = if compiler then withCompiler root work private argv else Proc.runNow (ProcessSpec argv root private "" 60000);
  (code, out) = case result of Ok (ProcessResult c o e) -> (c, o + e) | Err why -> (0 - 1, "{why}");
  ok = code == 0 and want != "" and String.contains want out and not (String.contains "PANIC" out);
  _ = print (if ok then "PASS {name}" else "FAIL {name}: exit {code}, expected \"{want}\"\n{ending 1200 out}");
  ok.

>! root = B.query ["/bin/pwd","-P"];
  names = args Unit;
  _ = K.check "usage: sol tools/hosted-fixtures.sol NAME..." (names != []);
  _ = K.check "run from the QOS root, with qos/qosp built (sol tools/build-host.sol plain)" (K.isFile "{root}/tools/hosted-fixtures.sol" and K.isFile "{root}/qos/qosp");
  fprisc = B.setting "FPRISC_ROOT" "{root}/../fprisc";
  env = [("FPRISC_ROOT",fprisc),("FPR_HOME",root),("FPR_PATH","{root}/programs:{fprisc}")];
  work = tempDir "qos-hosted-fixtures";
  jobs = List.map (start root work env) names;
  results = List.map (runOne root work env) (List.map built jobs);
  failed = List.len (List.filter (fn r -> not r) results);
  if failed == 0 then print "hosted fixtures: {List.len names} passed" else error "hosted fixtures: {failed} of {List.len names} failed".
