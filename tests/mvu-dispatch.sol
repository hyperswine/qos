# Inspect a full Dungeon --remarks log. This checks the named callback
# boundaries. A standalone unit can still contain indirect calls.
hot = ["ini","upd","sbs","vw","launch","frameApp","dispatch","stepInput","applyMsg",
       "loopM","loopEvents","updateOne","renderWorker","drawFrame","planFrame"].
driverLine line = Str.contains "/std/game.fpr:" line or Str.contains "/std/gameframe.fpr:" line or Str.contains "/mods/gamerun.fpr:" line.
isHot line = List.any (fn name -> Str.contains " in {name}@" line) hot.
check path =
  text = readPath path;
  if not (Str.contains "/std/game.fpr:" text and Str.contains "/std/gameframe.fpr:" text and Str.contains "linearity OK" text) then
    error "Expected a complete game and frame compiler report"
  else
    dynamic = List.filter (fn line -> driverLine line and Str.contains "<dynamic>" line) (Str.lines text);
    found = List.filter isHot dynamic;
    if found != [] then error (Str.join "\n" found)
    else print "MVU callback boundaries clear. Other dynamic helper remarks: {List.len dynamic}".
>! case args Unit of
    [path] -> check path
  | _ -> error "usage: sol tests/mvu-dispatch.sol REMARKS".
