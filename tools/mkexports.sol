# Intent: Emit a host app's export table assembly for plugins via elfqar.
# Neighbors: tools/mkimports.sol, tools/build-checkout-app.sol.

# An app's export table for its plugins (elfqar asm.exportTable).
Io = use "elfqar/solio".
Asm = use "elfqar/asm".
main : unsafe Unit -> Unit .

>! case args Unit of
    [elf,out] -> (case Asm.exportTable Io.io (Io.readFile elf) of Ok text -> writePath out text | Err why -> error why)
  | _ -> error "usage: mkexports.sol ELF OUTPUT".
