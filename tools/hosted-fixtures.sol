# Intent: Run QOS Portable test programs on the headless host and assert their `#: expect` line.
# Contract: `sol tools/hosted-fixtures.sol NAME...`; needs qos/qosp (tools/build-host.sol plain).
# Prints PASS or FAIL for each tests/NAME.fpr, and fails if any did.
# Neighbors: tools/native-fixtures.sol (the same for QOS Native), tools/corpus-check.sol
# (compiles every test and runs none), .github/workflows/ci.yml.

# For programs that need no compiler service, plugins or disk of their own.
# The builds run at the same time. The programs then run in turn on one hart,
# each for at most a minute, so a hang is a failure and not a stuck job.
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

runOne root work row =
  (name, status, log) = row;
  want = header "expect" (readPath "{root}/tests/{name}.fpr");
  if status != 0 then (_ = print "FAIL {name}: build exit {status}\n{ending 2000 log}"; False) else
  # no port is opened, and the host answers its own questions
  spec = ProcessSpec ["{root}/qos/qosp","--yes","{work}/{name}.qa"] root [("FPR_HARTS","1"),("FPR_PORT","0")] "" 60000;
  (code, out) = case Proc.runNow spec of Ok (ProcessResult c o e) -> (c, o + e) | Err why -> (0 - 1, "{why}");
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
  results = List.map (runOne root work) (List.map built jobs);
  failed = List.len (List.filter (fn r -> not r) results);
  if failed == 0 then print "hosted fixtures: {List.len names} passed" else error "hosted fixtures: {failed} of {List.len names} failed".
