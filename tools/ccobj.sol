# Intent: Parallel batch C object compiler dispatching up to 8 ccobj-worker processes at a time.
# Owns: flag/source argument splitting and bounded parallel worker orchestration.
# Neighbors: tools/ccobj-worker.sol, tools/sdk/sdk.sol.

K = use "sdk/sdk".
build : String -> String -> List String -> Unit .
build worker cache argv =
  (cc,sources) = splitArgs argv [];
  driver = (case cc of first :: _ -> first | [] -> error "expected compiler");
  runner = (case unwrap (Env.get "FPRC") of
      EnvText value -> if value != "" then [value,"sol"] else K.solCommand K.qosRoot
    | EnvMissing -> K.solCommand K.qosRoot);
  _ = K.mkdirs cache; scratch = tempDir "ccobj-version"; version = "{scratch}/version";
  spec = ProcessSpec [driver,"--version"] "" [] "" 0;
  job = K.need (Proc.start (PipelineSpec [spec] (PipeBytes (Bytes.empty Unit)) (PipeFileNew version) PipeOutputInherit 0 PipeFail));
  _ = finish job;
  print (String.join " " (compile (runner + [worker,cache,version]) cc sources (List.len sources))).

# ---- Helpers ----

splitArgs : (argv : List String | measure argv) -> List String -> (List String,List String) .
splitArgs argv flags = case argv of
    "--" :: sources -> (List.rev flags,sources)
  | flag :: rest -> splitArgs rest (flag :: flags)
  | [] -> error "expected -- before sources".
start prefix cc source =
  spec = ProcessSpec (prefix + [source] + cc) "" [] "" 0;
  K.need (Proc.start (PipelineSpec [spec] (PipeBytes (Bytes.empty Unit)) (PipeCapture 65536) PipeOutputInherit 0 PipeFail)).
finish job = case K.need (Proc.wait job) of
    PipelineResult 0 _ out _ -> String.trim (unwrap (Utf8.decode out))
  | PipelineResult code _ _ _ -> error "object worker exited {code}".
compile : List String -> List String -> List String -> (rem : Int | measure rem) -> List String .
compile prefix cc sources rem = if rem <= 0 then [] else case sources of
    [] -> []
  | _ -> jobs = List.map (start prefix cc) (List.take 8 sources);
         objects = List.map finish jobs;
         objects + compile prefix cc (List.drop 8 sources) (rem - 1).

>! case args Unit of worker :: cache :: rest -> build worker cache rest | _ -> error "expected WORKER CACHE CC FLAGS... -- SOURCE...".
