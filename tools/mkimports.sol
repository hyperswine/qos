# Intent: Emit a plugin's import stub assembly (a64, x64, or rv64) via elfqar.
# Neighbors: tools/mkexports.sol, tools/build-checkout-app.sol.

# A plugin's import stubs (elfqar asm.importStubs): ARCH is a64, x64 or rv64.
Io = use "elfqar/solio".
Asm = use "elfqar/asm".
main : unsafe Unit -> Unit .

>! case args Unit of
    [arch,elf,out] -> (case Asm.importStubs Io.io arch (Io.readFile elf) of Ok text -> writePath out text | Err why -> error why)
  | _ -> error "usage: mkimports.sol ARCH ELF OUTPUT".
