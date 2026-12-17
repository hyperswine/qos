# Intent: Generate or verify fpr.lock from every `use "spec#hash"` pin in tracked .fpr files.
# Owns: pin scanning, .fpr/versions.db and .fpr/store resolution, and CI staleness checks.
# Contract: `sol tools/fpr-lock.sol write|check`.

# Write or check fpr.lock: every `use "spec#hash"` pin in the tracked .fpr
# sources (outside .fpr/ and docs/), resolved to its committed version in
# .fpr/versions.db.
#   sol tools/fpr-lock.sol write   rewrite fpr.lock from the tree
#   sol tools/fpr-lock.sol check   fail if fpr.lock differs from the tree, or a
#                                  pin names no committed version (CI runs this)
B = use "sol/lib/build".
run : List String -> Unit .
run argv =
  root = B.query ["pwd","-P"];
  text = lockText root;
  bad = unknown text;
  _ = List.map (fn l -> print "pin not in .fpr/store (or a pre-1.0 16-digit pin: fpr repin): {l}") bad;
  case argv of
    ["write"] -> _ = writePath "{root}/fpr.lock" text; print "fpr.lock: {List.len (String.lines text) - 5} pins"
  | ["check"] -> if bad != [] then Script.exit 1
      else if readPath "{root}/fpr.lock" == text then print "fpr.lock: up to date"
      else _ = print "fpr.lock is stale: run sol tools/fpr-lock.sol write"; Script.exit 1
  | _ -> error "usage: sol tools/fpr-lock.sol write|check".

# ---- Helpers ----

header = "# fpr.lock -- do not edit by hand. Produced by `sol tools/fpr-lock.sol write`\n# (and checked in CI). Every `use \"spec#hash\"` pin in this tree, resolved\n# to its committed version (.fpr/versions.db) and content blob (.fpr/store).\n# A hash is b3: and 32 hex digits (BLAKE3).\n# spec  version  hash  pinned-by\n".
sources : String -> List String .
sources root = List.filter (fn f -> not (String.startsWith ".fpr/" f) and not (String.startsWith "docs/" f)) (String.lines (B.query ["git","-C",root,"ls-files","*.fpr"])).
# a module hash is b3: and 32 hex digits (BLAKE3, fpr 1.0); a 16-digit pre-1.0
# pin is listed so that check fails on it (fpr repin re-pins a tree)
pinned hash = String.len hash == 35 and String.startsWith "b3:" hash.
# the (spec, hash) a line pins, if any
pinOf line = if not (String.contains "use \"" line) then [] else (case String.split 34 line of
    _ :: target :: _ -> (case String.split 35 target of
        [spec, hash] -> if pinned hash or String.len hash == 16 then [(spec, hash)] else []
      | _ -> [])
  | _ -> []).
pinsIn root f = List.map (fn p -> (spec, hash) = p; (spec, hash, f)) (List.concat (List.map pinOf (String.lines (readPath "{root}/{f}")))).
# versions.db rows are "name version hash"
versionOf rows hash = case List.filter (fn r -> case String.words r of [_, _, h] -> h == hash | _ -> False) rows of
    r :: _ -> (case String.words r of [_, v, _] -> v | _ -> "?")
  | [] -> "?".
# a blob in .fpr/store with no versions.db row (written by `fpr pin --deps`)
# resolves but has no version: "-"; a pin with neither is "?" and fails check
versionIn root rows hash = if not (pinned hash) then "?" else case versionOf rows hash of
    "?" -> if (case Try.exists "{root}/.fpr/store/b3-{String.slice hash 3 35}.fpr" of Ok True -> True | _ -> False) then "-" else "?"
  | v -> v.
render root rows pin = (spec, hash, f) = pin; "{spec} {versionIn root rows hash} {hash} {f}".
lockText : String -> String .
lockText root =
  rows = String.lines (readPath "{root}/.fpr/versions.db");
  pins = List.concat (List.map (pinsIn root) (sources root));
  header + String.join "\n" (List.map (render root rows) pins) + "\n".
unknown text = List.filter (fn l -> String.contains " ? " l) (String.lines text).

>! run (args Unit).
