# Intent: Read-only QLog header-page inspector used when preserving existing disk records.
# Invariant: reads only the header page so arbitrary binary payloads remain untouched.
# Neighbors: tools/qlog-seed.sol, tools/mkdisk.sol.

K = use "sdk/sdk".
number s = if digits s then (case Try.parseInt s of Ok n -> n | Err _ -> -1) else -1.
# Read just the header page. Payloads may contain arbitrary binary data.
header source slot =
  dump = K.command ["od","-An","-v","-tu1","-j",str (slot * 4096),"-N","4096",source];
  codes = List.concat (List.map String.words (String.lines dump));
  text = String.join "" (List.map (fn w -> n = number w; if n > 127 then "?" else String.fromCode n) codes);
  String.words (case String.split 10 text of first :: _ -> first | [] -> "").
appendOld : String -> String -> String -> List String -> Int -> Int -> Int .
appendOld image dest scratch keys target limit =
  if K.pathExists image == False then target else
    src = "{scratch}/previous"; _ = K.copy image src;
    sizeWords = String.words (K.command ["wc","-c",src]);
    size = (case sizeWords of first :: _ -> number first | _ -> -1);
    pages = size / 4096;
    if pages < 1 or size % 4096 != 0 then target else
      (g1,h1) = seal (header src 0); (g2,h2) = seal (header src (pages - 1));
      head = (if g2 > g1 then h2 else h1);
      if head <= 1 or head > pages then target else copyRecords src dest scratch keys 1 head target limit (head - 1).

# ---- Helpers ----

digits s = s != "" and List.all (fn c -> c >= 48 and c <= 57) (String.codes s).
seal words = case words of
    "QLOG" :: head :: tags ->
      gens = List.filter (fn t -> String.startsWith "g" t and digits (K.dropChars 1 t)) tags;
      gen = (case gens of first :: _ -> number (K.dropChars 1 first) | [] -> 0);
      if number head >= 0 then (gen,number head) else (-1,0)
  | _ -> (-1,0).
copyRecords : String -> String -> String -> List String -> Int -> Int -> Int -> Int -> (rem : Int | measure rem) -> Int .
copyRecords src dest scratch keys pos head target limit rem =
  if rem <= 0 then target else if pos >= head then target else case header src pos of
    tag :: pages :: _ :: key :: _ ->
      n = number pages;
      if n < 0 or n >= head - pos or List.has tag ["QREC","QDEL","QBLK"] == False then target else
        skip = tag != "QBLK" and List.has key keys;
        next = (if skip then target else
          _ = K.check "preserved records exceed DATA partition" (n + 1 <= limit - target);
          _ = K.command ["dd","if={src}","of={dest}","bs=4096","skip={pos}","seek={target}","count={n + 1}","conv=notrunc"];
          target + n + 1);
        copyRecords src dest scratch keys (pos + n + 1) head next limit (rem - 1)
  | _ -> target.
