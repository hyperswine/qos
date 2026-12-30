# Intent: prove the public declarations reject wrong representations at
# compile time. Each row has a working control and one independently broken
# use. Never link or execute a probe. Run from the checkout, optionally
# with the staged SDK prefix to check a normal desktop project as well.
B = use "sol/lib/build".
K = use "sdk/sdk".

# The C graphics walker accepts several scene encodings. Check the shared
# result and UI list contract, without inventing a common scene type.
foreignCases = [
  ("caps","Sys.caps Unit == \"\"","Sys.caps Unit + 1"),
  ("storeReq","Sys.storeReq 3 \"\" == Ok \"\"","Sys.storeReq 3 7"),
  ("bindApp","Sys.bindApp \"Clock\"","Sys.bindApp 1"),
  ("bindStore","Sys.bindStore owner (Proto 1)","Sys.bindStore owner 1"),
  ("appsList","String.len (Apps.list Unit)","Apps.list Unit + 1"),
  ("appsRead","String.len (Apps.read \"Clock\")","Apps.read \"Clock\" + 1"),
  ("growLog","List.len (Sys.growLog 0)","String.len (Sys.growLog 0)"),
  ("pinMode","Pin.mode 0 1","Pin.mode \"pin\" 1"),
  ("pinRead","Pin.read 1","Pin.read \"pin\""),
  ("pinWrite","Pin.write 1 0","Pin.write \"pin\" 0"),
  ("pinWire","Pin.wire 1 2","Pin.wire 1 \"pin\""),
  ("pinFeed","Pin.feed 1 0 1","Pin.feed \"pin\" 0 1"),
  ("traceGet","Pin.tget 1","Pin.tget \"index\""),
  ("traceLen","Pin.tlen Unit","Pin.tlen \"pin\""),
  ("traceClear","Pin.tclear Unit","Pin.tclear 0"),
  ("pages","blkPages disk","blkPages 0"),
  ("read","String.len (blkRead disk 0)","blkRead disk 0 + 1"),
  ("readDevice","blkRead disk 1","blkRead 0 1"),
  ("write","blkWrite disk 0 \"page\"","blkWrite disk 0 1"),
  ("writeResult","blkWrite disk 0 \"page\" == Unit","blkWrite disk 0 \"page\" + 1"),
  ("writeDevice","blkWrite disk 1 \"page\"","blkWrite 0 1 \"page\""),
  ("flush","blkFlush disk","blkFlush \"disk\""),
  ("netClose","netClose 0 == Unit","netClose 0 + 1"),
  ("netPoll","netPoll 0 + 1","String.len (netPoll 0)"),
  ("netRead","String.len (netRead 1)","netRead 1 + 1"),
  ("netWrite","netWrite 1 \"packet\" + 1","netWrite 1 42"),
  ("time","timeNow Unit","timeNow \"clock\""),
  ("render","(draws,n) = glRender scene; draws + n","String.len (glRender scene)"),
  ("renderUi","(draws,n) = glRenderUi scene [] 1; draws + n","glRenderUi scene \"ui\" 1"),
  ("poll","(k,x,y) = inputPoll Unit; k + x + y","String.len (inputPoll Unit)"),
  ("sound","sndPlay (1,2,3,4,5,6)","sndPlay (1,2,3,4,5,\"delay\")")].

headers = "Mail = Type (Other | Proto Int).\nGfx = Type (Scene (List Int) (List Int) (List Int) Int).\nscene = Scene [] [] [] 1.\ndisk = device \"blk\".\n".
logCases = [
  ("meta","Q.Meta 1 2 0 1 10 10 0","Q.Meta 1 \"2\" 0 1 10 10 0"),
  ("rec","Q.Rec \"QREC\" 1 2 \"a\"","Q.Rec \"QREC\" 1 \"2\" \"a\""),
  ("recH","Q.RecH \"QREC\" 1 2 \"a\" 42","Q.RecH \"QREC\" 1 2 \"a\" \"hash\""),
  ("index","Q.RI 1 2 False [\"a\"]","Q.RI 1 2 False [3]"),
  ("entry","Q.Ent \"a\" 1 2 0 2 Q.Uncached","Q.Ent \"a\" 1 2 0 2 \"cached\"")].
# The legacy index carries the same byte count through every scan step.
# Try a String there even for helpers that only pass the entry through.
scanCases = [
  ("countIndex","Q.idxCount [(\"u\",1,2)] \"u\"","Q.idxCount [(\"u\",1,\"2\")] \"u\""),
  ("dropIndex","Q.dropUrl [(\"u\",1,2)] \"u\"","Q.dropUrl [(\"u\",1,\"2\")] \"u\""),
  ("startScan","Q.siGo src 1 1 [(\"u\",1,2)]","Q.siGo src 1 1 [(\"u\",1,\"2\")]"),
  ("stepScan","Q.siStep src 1 1 [(\"u\",1,2)] (Ok rec)","Q.siStep src 1 1 [(\"u\",1,\"2\")] (Ok rec)"),
  ("hitScan","Q.siHit src 1 1 [(\"u\",1,2)] rec","Q.siHit src 1 1 [(\"u\",1,\"2\")] rec"),
  ("hitScan2","Q.siHit2 src 1 1 [(\"u\",1,2)] rec","Q.siHit2 src 1 1 [(\"u\",1,\"2\")] rec")].
manifestCases = [
  ("top","M.Top \"n\" \"id\" \"e\" \"v\" \"m\" \"abi\" \"s\"","M.Top \"n\" 3 \"e\" \"v\" \"m\" \"abi\" \"s\""),
  ("man","M.Man \"n\" \"id\" \"e\" \"v\" \"m\" \"abi\" \"s\" [(\"/a\",\"rw\")] []","M.Man \"n\" \"id\" \"e\" \"v\" \"m\" \"abi\" \"s\" [\"/a\"] []"),
  ("img","I.Img 0 1 2 3 4 5 \"a\" \"b\"","I.Img 0 1 2 3 4 5 6 \"b\"")].
gameCases = [
  ("door","D.Door 1","D.Door \"id\""),
  ("key","D.Key 1","D.Key \"id\""),
  ("portal","D.Portal 1","D.Portal False"),
  ("object","D.Ob D.Wall 1 2","D.Ob 1 1 2"),
  ("enemy","D.En 1 2 3 4","D.En 1 2 3 \"hp\""),
  ("all","D.GAll [D.GExit]","D.GAll [1]"),
  ("any","D.GAny [D.GExit]","D.GAny D.GExit")].

checkResult name valid spec =
  ProcessResult code out err = K.need (Proc.runNow spec);
  log = out + err;
  # A wrong argument reads "I expected `Int` for argument 1 of `f`, ..." from
  # the compiler that says which side was promised, and "Type mismatch in
  # application of f" from the ones before it; an operator keeps "Type
  # mismatch in (+)" in both. Either sentence under the banner is the refusal.
  # A wrong argument that fixes a declared parameter's type reads "The
  # signature of `f` says ..., but its definition has type ..." (bindStore).
  mismatch = String.contains "TYPE ERRORS" log and (String.contains "Type mismatch" log or String.contains "I expected `" log or String.contains "The signature of `" log);
  ok = if valid then code == 0 else code == 1 and mismatch;
  K.check "{name} valid={valid} exited {code}\n{String.slice log 0 (Numeric.min 1800 (String.len log))}" ok.

# Each invalid expression gets its own invocation. An earlier error cannot
# accidentally satisfy another assertion, even when two calls share a name.
probe root fpr work imports (name,good,bad) =
  file = "{work}/{name}.fpr";
  env = [("FPR_HOME",root),("FPR_PATH","{root}/programs:{fpr}"),("FPR_FOREIGN","{root}/core/foreign.fpr")];
  argv = ["{fpr}/fpr","compile","--target=qa64","--editor-json","--prelude={fpr}/core/prelude.fpr",file,"/dev/null"];
  spec = ProcessSpec argv root env "" 120000;
  prefix = "unsafe extbase.\n{imports}" + (if name == "bindStore" then "bind : Actor Mail -> Unit.\nbind owner = " else "main = ");
  suffix = if name == "bindStore" then ".\nmain = Unit.\n" else ".\n";
  _ = K.writeText file "{prefix}{good}{suffix}";
  _ = checkResult name True spec;
  _ = K.writeText file "{prefix}{bad}{suffix}";
  _ = checkResult name False spec;
  print "PASS {name}".

sdkProbe qos project original (name,good,bad) =
  path = "{project}/main.fpr";
  spec = ProcessSpec [qos,"check"] project [] "" 120000;
  _ = K.writeText path (String.replace "count = 0" "count = ({good})" original);
  _ = checkResult name True spec;
  _ = K.writeText path (String.replace "count = 0" "count = ({bad})" original);
  _ = checkResult name False spec;
  print "PASS SDK {name}".
sdk prefix work =
  qos = "{prefix}/bin/qos";
  project = "{work}/counter";
  _ = K.command [qos,"new",project];
  source = K.readText "{project}/main.fpr";
  _ = K.check "counter template changed" (String.contains "count = 0" source);
  _ = List.map (sdkProbe qos project source)
    [("caps","String.len (Sys.caps Unit)","1 + Sys.caps Unit"),
     ("pin","Pin.read 1","Pin.read \"pin\""),
     ("block","blkPages (device \"blk\")","blkPages 0")];
  print "SDK type checks passed".

checkout root work =
  fpr = B.setting "FPRISC_ROOT" "{root}/../fprisc";
  run = probe root fpr work;
  _ = List.map (run headers) foreignCases;
  logImport = "Q = use \"mods/qlog\".\n";
  _ = List.map (run logImport) logCases;
  _ = List.map (run (logImport + "src = Q.Direct (device \"blk\").\nrec = Q.Rec \"QREC\" 1 2 \"u\".\n")) scanCases;
  _ = List.map (run "M = use \"mods/manifest\".\nI = use \"mods/qaimg\".\n") manifestCases;
  _ = List.map (run "D = use \"mods/dungeonrules\".\n") gameCases;
  print "Checkout type checks passed".

>! work = tempDir "qos-types";
  case args Unit of
    [] -> checkout (K.qosRoot) work
  | [prefix] -> sdk (K.realpath prefix) work
  | _ -> error "usage: sol tools/typed-apis.sol [SDK_PREFIX]".
