# Intent: Compile every program in programs/ and tests/ for QOS Portable (qa64) with the pinned compiler.
# Neighbors: tools/build-checkout-app.sol, .github/workflows/ci.yml.

# The qa64 corpus check.
#
#   sol tools/corpus-check.sol [--jobs N]
#
# Run from the qos checkout with FPRISC_ROOT set to the pinned fprisc tree.
# Each programs/*.fpr and tests/*.fpr is compiled to assembly for QOS
# Portable (--target=qa64), N at a time (default 4). A file without `main`
# is a library unit that other tests import, so it counts as checked by
# them. Prints ok/FAIL per file and the start of each failure's log, and
# fails if any program does not compile. The type-check steps in CI cover
# only the SDK modules and a few services, so before this check a change
# could break programs and tests with CI green.
B = use "sol/lib/build".
K = use "sdk/sdk".

Outcome = Type (Compiled | Library | Failed String).

# one compile job, its assembly in its own directory under work; stdout and
# stderr are captured (a compile error is far below the 16 MiB limit)
start fpr root work file =
  dir = "{work}/{String.replace "/" "_" file}";
  _ = B.command ["mkdir", "-p", dir];
  # sdk and sdk/portable hold the qos/ modules that an installed SDK supplies
  env = [("FPRISC_ROOT", fpr), ("FPR_HOME", root), ("FPR_PATH", "{root}/programs:{root}/sdk:{root}/sdk/portable:{fpr}"),
         ("FPR_FOREIGN", "{root}/core/foreign.fpr"), ("LC_ALL", "C.UTF-8")];
  argv = ["/usr/bin/env", "-u", "GHCRTS", "{fpr}/fpr", "compile", "--target=qa64", "--prelude={fpr}/core/prelude.fpr", file, "{dir}/out.s"];
  spec = ProcessSpec argv root env "" 0;
  (file, K.need (Proc.start (PipelineSpec [spec] (PipeBytes (Bytes.empty Unit)) (PipeCapture 16777216) (PipeCapture 16777216) 0 PipeFail))).

finish row =
  (file, job) = row;
  (status, whole) = case K.need (Proc.wait job) of PipelineResult code _ out err -> (code, decoded out + String.join "" (List.map decoded err));
  text = String.slice whole 0 (if String.len whole < 4000 then String.len whole else 4000);
  outcome = if status == 0 then Compiled
    else if String.contains "has no `main`" text then Library
    else Failed text;
  _ = print (case outcome of
      Compiled -> "ok      {file}"
    | Library -> "library {file}"
    | Failed _ -> "FAIL    {file}");
  (file, outcome).

# the files in batches of `jobs`
compileAll : String -> String -> String -> Int -> List String -> (rem : Int | measure rem) -> List (String, Outcome) .
compileAll fpr root work jobs files rem = if rem <= 0 then [] else case files of
    [] -> []
  | _ -> batch = List.take jobs files;
         started = List.map (start fpr root work) batch;
         done = List.map finish started;
         done + compileAll fpr root work jobs (List.drop jobs files) (rem - 1).

decoded bytes = case Utf8.decode bytes of Ok t -> t | Err _ -> "(output is not UTF-8)".

failed pair = case pair of (_, Failed _) -> True | _ -> False.
library pair = case pair of (_, Library) -> True | _ -> False.

report pair = case pair of
    (file, Failed text) -> print "\n== {file}\n{text}"
  | _ -> Unit.

jobsOf argv = case argv of
    [] -> 4
  | ["--jobs", n] -> (case Try.parseInt n of Ok j -> if j > 0 then j else error "--jobs must be positive" | Err _ -> error "--jobs takes a number")
  | _ -> error "usage: sol tools/corpus-check.sol [--jobs N]".

>! jobs = jobsOf (args Unit);
  root = B.query ["pwd", "-P"];
  _ = (if B.testPath "-f" "{root}/tools/corpus-check.sol" then Unit else error "run from the qos checkout");
  fpr = B.setting "FPRISC_ROOT" "";
  _ = (if fpr != "" and B.testPath "-x" "{fpr}/fpr" then Unit else error "set FPRISC_ROOT to a built fprisc tree");
  files = List.filter (fn f -> f != "") (String.lines (B.query ["sh", "-c", "ls programs/*.fpr tests/*.fpr | LC_ALL=C sort"]));
  work = B.query ["mktemp", "-d", "/tmp/qos-corpus.XXXXXX"];
  results = compileAll fpr root work jobs files (List.len files);
  bad = List.filter failed results;
  _ = List.map report bad;
  _ = B.command ["rm", "-rf", work];
  compiled = List.len results - List.len bad - List.len (List.filter library results);
  summary = "qa64 corpus: {compiled} compiled, {List.len (List.filter library results)} library units, {List.len bad} failed";
  if bad == [] then print summary else error summary.
