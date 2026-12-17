# Inspect a complete Dungeon --remarks log. A generic unit can contain
# indirect calls even when no specialization attempt was reported.
hot = ["init","update","subs","view","ini","upd","sbs","vw","launch","frameApp",
       "launchWith","sessionFor","change","renderView","startRender","renderStep",
       "beginFrames","driveFrames","driverStep","dispatch","stepInput","applyMsg","loopM","loopEvents","liveBatch",
       "liveStep","updateOne","renderWorker","drawFrame","planFrame","gUpd","gVl"].
driverLine line = List.any (fn path -> String.contains path line)
  ["std/game.fpr:","std/gameframe.fpr:","mods/gamerun.fpr:","mods/dungeonapp.fpr:","programs/dungeon.fpr:"].
isHot line = List.any (fn name -> String.contains " in {name}@" line or String.contains " in {name}:" line) hot.
check path =
  text = readPath path;
  required = ["std/game.fpr:","std/gameframe.fpr:","programs/dungeon.fpr:","linearity OK",
              "typed-ir-backend: loopM@","typed-ir-backend: loopEvents@","typed-ir-backend: renderWorker@",
              "typed-ir-backend: applyMsg@","typed-ir-backend: vw@","typed-ir-backend: sbs@"];
  missing = List.filter (fn need -> not (String.contains need text)) required;
  if missing != [] then error "Incomplete Dungeon compiler report. Missing {missing}"
  else
    dynamic = List.filter (fn line -> String.contains "<dynamic>" line and driverLine line) (String.lines text);
    found = List.filter isHot dynamic;
    if found != [] then error (String.join "\n" found)
    else print "No dynamic remarks at named MVU boundaries. Other driver and app helper remarks: {List.len dynamic}".
# QA64 native emits one fpr_applyN fallback per unresolved application
# alongside its fast indirect branches. These are static sites, not samples.
routine line = case String.words line of
    "#" :: "fn" :: ident :: _ -> (case String.split 64 ident of first :: _ -> first | [] -> "")
  | _ -> "".
finish name count rows = if name == "main" or List.has name hot then (name,count) :: rows else rows.
countLine state line =
  (name,count,rows) = state;
  if String.startsWith "# fn " line then (routine line,0,finish name count rows)
  else if String.trim line == "bl fpr_applyN" then (name,count + 1,rows) else state.
unitSites path =
  text = readPath path;
  if String.contains "# fn loopEvents@" text or String.contains "# fn applyMsg@" text then
    (name,count,rows) = List.fold countLine ("",0,[]) (String.lines text);
    finish name count rows
  else [].
assembly manifest =
  paths = List.filter (fn path -> path != "") (String.lines (readPath manifest));
  rows = List.concat (List.map unitSites paths);
  names = List.map (fn row -> (name,n) = row; name) rows;
  if not (List.has "loopEvents" names and List.has "applyMsg" names and List.has "vw" names) then
    error "Missing QA64 frame or application code"
  else
    _ = List.map (fn row -> (name,n) = row; print "{name} {n}") rows;
    print "Static QA64 callback fallback sites in the named frame and game functions".

# Follow direct branches and the addresses of worker closures in the root
# unit. Generic exports also exist in the imported units. Counting their
# bodies alone gives no evidence about which callbacks Dungeon invokes.
suffix prefix text = String.slice text (String.len prefix) (String.len text).
worker = "_x24typed_x2emono_x2emain_x2e".
rootEdge (source,edges) line =
  if String.startsWith "# fn " line then ("",edges)
  else if source == "" and not (String.contains ".globl fpr_fn_" line) then ("",edges)
  else case String.words line of
      [".globl",symbol] -> if String.startsWith "fpr_fn_" symbol then
        name = suffix "fpr_fn_" symbol;
        (if name == "main" or String.startsWith worker name then name else "",edges)
        else ("",edges)
    | [op,symbol] -> if (op == "bl" or op == "b") and String.startsWith "fpr_fn_" symbol then
        (source,(source,suffix "fpr_fn_" symbol,True) :: edges) else (source,edges)
    | ["adrp",reg,symbol] -> if String.startsWith "fpr_obj_" symbol then
        (source,(source,suffix "fpr_obj_" symbol,False) :: edges) else (source,edges)
    | _ -> (source,edges).
expand edges seen ignored =
  List.fold (fn found edge -> (source,target,direct) = edge;
    if List.has source found and String.startsWith worker target and not (List.has target found)
    then target :: found else found) seen edges.
reachable lines =
  (_,edges) = List.fold rootEdge ("",[]) lines;
  nodes = List.filter (fn edge -> (source,target,direct) = edge; String.startsWith worker target) edges;
  seen = List.fold (expand edges) ["main"] nodes;
  active = List.filter (fn edge -> (source,target,direct) = edge; List.has source seen) edges;
  calls = List.map (fn edge -> (source,target,direct) = edge; target)
    (List.filter (fn edge -> (source,target,direct) = edge; direct) active);
  # Distinguish the application subscriptions from the core list traversal.
  units = List.filter (fn edge -> (source,target,direct) = edge;
    source == "main" and not direct and String.startsWith "update_x40" target) active;
  unit = case units of
      [edge] -> (source,target,direct) = edge; suffix "update" target
    | _ -> error "Missing unique Dungeon update identity";
  need = ["view","update{unit}","subscriptions{unit}"];
  missing = List.filter (fn name -> not (List.has name calls)) need;
  generic = List.filter (fn edge -> (source,target,direct) = edge;
    List.any (fn prefix -> String.startsWith prefix target)
      ["liveStep_x40","updateOne_x40","renderStep_x40","applyMsg_x40","gVl_x40","gUpd_x40"]) active;
  if missing != [] or generic != [] or not (List.any (String.startsWith "initModel_x40") calls)
    then error "Incomplete Dungeon specialization: missing {missing}, generic {generic}, check initModel"
    else print "Dungeon entry and {List.len seen - 1} reachable workers include direct initialization, update, subscriptions and view".

# Root functions are emitted separately from the imported units. Inspect
# main as well so an indirect launch is visible even with clean remarks.
entry path =
  text = readPath path;
  if not (String.contains "# fn main " text and String.contains "# fn view " text) then
    error "Expected the Dungeon root assembly"
  else
    lines = String.lines text;
    (last,count,prior) = List.fold countLine ("",0,[]) lines;
    rows = finish last count prior;
    case List.filter (fn row -> (name,n) = row; name == "main") rows of
        [row] -> (name,n) = row; if n == 0 then reachable lines else error "Indirect Dungeon launch in main ({n} fallback sites)"
      | _ -> error "Expected one Dungeon main routine".

>! case args Unit of
    [path] -> check path
  | [path,manifest] -> _ = check path; assembly manifest
  | [path,manifest,root] -> _ = check path; _ = entry root; assembly manifest
  | _ -> error "usage: sol tests/mvu-dispatch.sol REMARKS [QA64.s.units [QA64.s]]".
