# Intent: Pack a linked ELF (ELF64 or ELF32) and manifest into a QAR2 (.qa) archive via elfqar.
# Neighbors: tools/build-checkout-app.sol, tools/build-process-app.sol, programs/mods/qar.fpr.

# QAR2 archives from a linked ELF, written by the elfqar library
# (ELF64 or ELF32; relocations checked against the moved link).
Publish = use "lib/publish".
Io = use "elfqar/solio".
Qar = use "elfqar/qar".
O = use "std/option".
nativeFields versions = case versions of
    [native] -> "nativeabi {abiVersion native}\n"
  | [native,actors,memory] -> "nativeabi {abiVersion native}\nplaneactors {abiVersion actors}\nplanememory {abiVersion memory}\n"
  | _ -> error "expected a native ABI version and optionally two plane ABI versions".
pack : unsafe String -> String -> String -> String -> Int -> Bool -> Bool -> String -> Unit .
pack man input moved dest delta relocatable plugin extra =
  opts = {relocatable = relocatable, moved = (if moved == "" then O.None else O.Some (Io.readFile moved)), delta = delta, imports = plugin, extra = extra};
  Publish.bytesNow dest (need (Qar.write Io.io (readPath man) (Io.readFile input) opts)).

# ---- Helpers ----

need result = case result of Ok value -> value | Err why -> error "{why}".
abiVersion text =
  value = parseInt text;
  if and (value > 0) (value <= 999999999) then value else error "ABI version outside 1..999999999".
main : unsafe Unit -> Unit .

>! case args Unit of ["fixed",man,input,dest] -> pack man input "" dest 0 False False ""
  | [mode,man,input,moved,delta,dest] ->
    if List.has mode ["plugin","process"] then pack man input moved dest (parseInt delta) True (mode == "plugin") "" else error "unknown archive mode {mode}"
  | mode :: man :: input :: moved :: delta :: dest :: versions ->
    if List.has mode ["native","native-plugin"] then pack man input moved dest (parseInt delta) True (mode == "native-plugin") (nativeFields versions)
    else error "unknown archive mode {mode}"
  | _ -> error "usage: qa-pack.sol process|plugin|native MANIFEST ELF MOVED_ELF DELTA OUTPUT [NATIVE_ABI [ACTORS_ABI MEMORY_ABI]]".
