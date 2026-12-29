# Intent: the build steps every board's server kernel shares
# (tools/build-spectre-spu.sol, tools/build-esp32p4.sol).
K = use "../../tools/sdk/sdk".

# A seed folder as an assembly table of {path, first byte, end}, the files'
# bytes included from where they are (hal/os/os.c os_seed_files). An empty
# name means no folder: the table is then empty.
seedTable dir =
  files = if dir == "" then [] else K.sortText (K.lines (K.command ["/usr/bin/find", dir, "-type", "f"]));
  rel path = K.dropChars (String.len dir + 1) path;
  _ = List.map (fn path -> K.check "a seed file's path holds a double quote or a backslash, which the table cannot carry: {path}"
        (not (String.contains "\"" path) and not (String.contains "\\" path))) files;
  numbered = List.zip (List.range 0 (List.len files)) files;
  rows = List.map (fn (i, _) -> "  .word seed_path_{i}, seed_from_{i}, seed_end_{i}") numbered;
  bodies = List.map (fn (i, path) -> "seed_path_{i}: .asciz \"{rel path}\"\nseed_from_{i}: .incbin \"{path}\"\nseed_end_{i}:") numbered;
  String.join "\n" (["  .section .rodata", "  .balign 4", "  .globl os_seed_files", "os_seed_files:"] + rows + ["  .word 0, 0, 0"] + bodies + [""]).
