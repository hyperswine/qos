# Shared by the leaf timing experiment's Sol scripts.
unsafe program.
K = use "../../../../../tools/sdk/sdk".
J = use "../../../../../tools/lib/json".
words text = List.filter (fn w -> w != "") (String.split 32 (String.join " " (String.split 9 (String.trim text)))).
digit c = if c >= 48 and c <= 57 then c - 48 else if c >= 97 and c <= 102 then c - 87 else 0 - 1.
isHex text = text != "" and List.all (fn c -> digit c >= 0) (String.codes text).
hex text = List.fold (fn acc c -> acc * 16 + digit c) 0 (String.codes text).
hex8 w = String.len w == 8 and isHex w.
# every "W xxxxxxxx ..." sample of `width` 8-digit hex words, in order, as numbers
takeHex n ws acc = if n == 0 then Ok (List.rev acc, ws) else case ws of
    w :: rest -> (if hex8 w then takeHex (n - 1) rest (hex w :: acc) else Err Unit)
  | [] -> Err Unit.
samplesIn width ws acc = case ws of
    [] -> List.rev acc
  | w :: rest -> (if String.len w > 0 and String.slice w (String.len w - 1) (String.len w) == "W" then (case takeHex width rest [] of
        Ok (row, more) -> samplesIn width more (row :: acc)
      | Err _ -> samplesIn width rest acc) else samplesIn width rest acc).
samples width text = samplesIn width (List.concat (List.map words (String.split 10 text))) [].
# (value, count) pairs, values ascending
bump v pairs = case pairs of
    [] -> [(v, 1)]
  | (x, n) :: rest -> (if x == v then (x, n + 1) :: rest else if v < x then (v, 1) :: pairs else (x, n) :: bump v rest).
histogram values = List.fold (fn acc v -> bump v acc) [] values.
histogramJson values = J.JObj (List.map (fn p -> (v, n) = p; ("{v}", J.JNum n)) (histogram values)).
# objdump lines "  138:  ff010113  addi sp,sp,-16" as (address, encoding, operation, operands)
op line = case words line of
    at :: code :: name :: rest -> (if String.len at > 1 and String.slice at (String.len at - 1) (String.len at) == ":" and isHex (String.slice at 0 (String.len at - 1)) and hex8 code
        then [(String.slice at 0 (String.len at - 1), code, name, String.join " " rest)] else [])
  | _ -> [].
ops text = List.concat (List.map op (String.split 10 text)).
