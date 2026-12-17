# Intent: Shared filesystem, process, hashing, JSON, and git helpers for QOS Sol build and SDK tools.
# Owns: need/check, command/git/sha256, file/dir/temp utilities, and deterministic sorting.
# Neighbors: tools/stage-portable-sdk.sol, tools/package-portable-sdk.sol, tools/build-host.sol.

# sdk.sol -- what the SDK stager and packager share (tools/stage-portable-sdk.sol,
# tools/package-portable-sdk.sol).
#
# Every file operation here is IMMEDIATE (streams, digest streams, and cp/ln/
# chmod/find/tar run as processes): the stager builds a tree and hashes it in
# one run, so it must not take transactional observations a later step of
# the same run would invalidate.
P = use "sol/lib/proc".
J = use "../lib/json".
D = use "sol/lib/digest".

Sort = use "sort".

need r = case r of Ok x -> x | Err why -> error "{why}".
check why yes = if yes then Unit else error why.

# a tool's stdout; its failure is the script's
command argv = need (P.output (Proc.runNow (P.withTimeout 1800000 (P.spec argv)))).
commandIn dir argv = need (P.output (Proc.runNow (P.withTimeout 1800000 (P.inDir dir (P.spec argv))))).

trimEnd t = String.trim t.
dropChars n t = String.slice t n (String.len t).
sortBy : (a -> String) -> List a -> List a .
sortBy key xs = Sort.sortBy key xs.
sortText : List String -> List String .
sortText xs = Sort.sortText xs.
lines text = List.filter (fn s -> s != "") (String.split 10 text).

pathExists path = status ["/bin/test", "-e", path] == 0.
isFile path = status ["/bin/test", "-f", path] == 0.
pathIsLink path = status ["/bin/test", "-L", path] == 0.
realpath path = trimEnd (command ["/bin/realpath", path]).
mkdirs path = _ = command ["/bin/mkdir", "-p", path]; Unit.
# a copy that keeps the mode (shutil.copy2), following links
copy from to =
  _ = mkdirs (parent to);
  _ = command ["/bin/cp", "-pL", from, to];
  Unit.
copyTree from to = _ = command ["/bin/cp", "-pPR", from, to]; Unit.
symlink target name = _ = command ["/bin/ln", "-s", target, name]; Unit.
writable tree = _ = command ["/bin/chmod", "-R", "u+w", tree]; Unit.

parent p = case String.split 47 p of
    [] -> "."
  | parts -> if List.len parts <= 1 then "." else String.join "/" (List.take (List.len parts - 1) parts).
baseName p = case List.rev (String.split 47 p) of x :: _ -> x | [] -> p.
suffix p =
  b = baseName p;
  case List.rev (String.split 46 b) of
    x :: _ :: _ -> if String.startsWith "." b and List.len (String.split 46 b) == 2 then "" else ".{x}"
  | _ -> "".

# the regular files under dir, relative and sorted (links are not followed)
files : String -> List String .
files dir = sortText (List.map (fn p -> dropChars (String.len dir + 1) p) (lines (command ["/usr/bin/find", dir, "-type", "f"]))).

sha256 path = need (D.sha256File path).

readText path =
  r = need (Stream.openRead path 65536);
  (result, r2) = Stream.foldChunks (fn acc b -> b :: acc) [] r;
  _ = need (Stream.closeRead r2);
  need (Utf8.decode (Bytes.concat (List.rev (need result)))).

# written now: bytes to private scratch, then published in place
writeText path text =
  scratch = tempDir "sdk-write";
  w = need (Stream.openWrite "{scratch}/bytes" 16777216);
  (result, w2) = Stream.writeChunk (need (Utf8.encode text)) w;
  _ = need (Stream.closeWrite w2);
  _ = need result;
  _ = need (Fs.copyPublishNow "{scratch}/bytes" path 65536 True);
  Unit.

writeJson path value = writeText path "{J.pretty value}\n".

# { relative path: sha256 } of every file under root, except the inventory itself
inventory : String -> J.Json .
inventory root = J.JObj (List.map (fn name -> (name, J.JStr (sha256 "{root}/{name}")))
  (List.filter (fn name -> baseName name != "files.sha256.json") (files root))).

# One hash over the platform inventory, as qos build computes it:
# sha256 of the sorted lines "SHA  NAME\n".
platformDigest : List (String, String) -> String .
platformDigest pairs = sha256Text (String.join "" (List.map (fn p -> (name, sha) = p; "{sha}  {name}\n") (sortBy (fn p -> (name, _) = p; name) pairs))).

field key value = need (J.get key value).
text key value = need (J.text (field key value)).
textOr d key value = case J.get key value of Ok (J.JStr t) -> t | _ -> d.
truthy key value = case J.get key value of
    Ok (J.JBool b) -> b
  | Ok (J.JObj (_ :: _)) -> True
  | Ok (J.JArr (_ :: _)) -> True
  | Ok (J.JStr t) -> t != ""
  | Ok (J.JNum n) -> n != 0
  | _ -> False.

git tree argv = command (["/usr/bin/git", "-C", tree] + argv).
revision tree = trimEnd (git tree ["rev-parse", "HEAD"]).
dirty tree = trimEnd (git tree ["status", "--porcelain"]) != "".

# the number after `#define NAME` in a C header
defineOf : String -> String -> String .
defineOf name text = case List.filter (fn l -> String.startsWith "#define {name} " l or String.startsWith "#define {name}\t" l) (lines text) of
    l :: _ -> digitsOf (String.trim (dropChars (String.len "#define {name}") l))
  | [] -> error "no #define {name}".
# the number in `NAME = N` at the start of a line (Codegen.hs codegenRev)
bindingOf : String -> String -> String .
bindingOf name text = case List.filter (fn l -> String.startsWith "{name} = " l) (lines text) of
    l :: _ -> digitsOf (String.trim (dropChars (String.len "{name} = ") l))
  | [] -> error "no {name} binding".

# ---- the Sol that runs qos's scripts and their child steps ------------------
# qos's scripts follow fprisc main (>! statements, sol/lib names), not a
# released Sol, so they run with the FP-RISC checkout's fpr:
#   ../fprisc/fpr sol tools/qbuild.sol ...
# A child step uses $SOL when it is set (one executable), else that checkout's
# `fpr sol`. The checkout: FPRISC_ROOT, else toolchain/ when .installed
# exists, else fprisc.path, else ../fprisc (as tools/build-checkout-app.sol).
envText name = case need (Env.get name) of EnvText v -> v | EnvMissing -> "".
fpriscRoot root =
  given = envText "FPRISC_ROOT";
  if given != "" then given
  else if isFile "{root}/.installed" then "{root}/toolchain"
  else if isFile "{root}/fprisc.path" then String.trim (readText "{root}/fprisc.path")
  else "{root}/../fprisc".
solCommand root =
  given = envText "SOL";
  if given != "" then [given] else ["{fpriscRoot root}/fpr", "sol"].
# the same, for a script that does not know the qos root: the enclosing
# git checkout
qosRoot = trimEnd (command ["/usr/bin/git", "rev-parse", "--show-toplevel"]).

# ---- Helpers ----

# Ok code, whatever it is
status argv = case Proc.runNow (P.withTimeout 1800000 (P.spec argv)) of
    Ok (ProcessResult code _ _) -> code
  | Err why -> error why.
sha256Text text = Hex.encode (Sha256.bytes (need (Utf8.encode text))).
has key value = case J.get key value of Ok _ -> True | Err _ -> False.

# the leading decimal digits of a word ("22u /* ... */" -> "22")
digitsOf : String -> String .
digitsOf t = String.slice t 0 (digitsEnd t 0 (String.len t)).
digitsEnd : String -> Int -> (rem : Int | measure rem) -> Int .
digitsEnd t i rem = if rem <= 0 then i else if String.at t i >= 48 and String.at t i <= 57 then digitsEnd t (i + 1) (rem - 1) else i.
