# Intent: Stage host build tools (make, gcc, as, ld, compiler, sol, optional daemon) into the Pi4 SDK.
# Neighbors: tools/pi4/compiler-sdk-libs.sol, tools/pi4/compiler-sdk-build.sol.

J = use "../lib/json".
stage sdk compiler sol daemon =
  bin = "{sdk}/bin";
  _ = command ["mkdir","-p",bin,"{sdk}/lib","{sdk}/qos","{sdk}/fprisc"];
  roots = List.map (fn name -> copyTool (resolve name) "{bin}/{name}") ["make","gcc","as","ld"];
  ProcessResult code out err = unwrap (Proc.runNow (ProcessSpec ["gcc","-print-prog-name=collect2"] "" [] "" 0));
  _ = (if code == 0 then Unit else error "gcc collect2 lookup failed: {err}");
  collectPath = copyTool (String.trim out) "{bin}/collect2";
  fpr = copyTool compiler "{sdk}/fprisc/fpr";
  _ = command ["ln","-s","fpr","{sdk}/fprisc/fprc"];
  solRoots = (if sol == "" then
      _ = command ["ln","-s","../fprisc/fpr","{bin}/sol"]; []
    else [copyTool sol "{bin}/sol"]);
  served = if daemon == "" then [] else [copyTool daemon "{bin}/qos-fprd"];
  print (J.render (J.JArr (List.map J.JStr (List.concat [roots,[collectPath,fpr],solRoots,served])))).

# ---- Helpers ----

command argv = case Proc.streamNow (ProcessSpec argv "" [] "" 0) of
    Ok 0 -> Unit | failed -> error "tool staging failed: {argv}: {failed}".
copyTool from dest =
  _ = command ["cp","-pL",from,dest]; dest.
resolve name =
  ProcessResult code out err = unwrap (Proc.runNow (ProcessSpec ["which",name] "" [] "" 0));
  if code == 0 then String.trim out else error "missing SDK build tool {name}: {err}".

>! case args Unit of [sdk,compiler,sol,daemon] -> stage sdk compiler sol daemon
  | _ -> error "expected SDK COMPILER SOL_OR_EMPTY DAEMON_OR_EMPTY".
