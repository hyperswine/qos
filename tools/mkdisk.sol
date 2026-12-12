# Intent: CLI entrypoint for creating or preserving QLog-seeded QOS disk images.
# Contract: `mkdisk.sol [--preserve] [--record URL FILE ...] IMAGE SIZE_MIB [APP...]`.
# Neighbors: tools/qlog-seed.sol, tools/qlog-preserve.sol.

Seed = use "qlog-seed".
J = use "lib/json".
buildArgs : Bool -> List (String,String) -> (argv : List String | measure argv) -> Unit .
buildArgs preserve extra argv = case argv of
    "--record" :: url :: file :: rest -> buildArgs preserve ((url,file) :: extra) rest
  | "--record" :: _ -> error "--record requires URL FILE"
  | image :: size :: apps -> Seed.freshDisk image (unwrap (J.num (unwrap (J.parse size)))) apps (List.rev extra) preserve
  | _ -> error "usage: mkdisk.sol [--record URL FILE ...] IMAGE SIZE_MIB [APP...]".

>! case args Unit of "--preserve" :: rest -> buildArgs True [] rest | argv -> buildArgs False [] argv.
