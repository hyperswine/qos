# Vendored from FP-RISC Sol 0.13.1 (sol/lib/json.sol), which qos's pinned
# scripts were written against. fprisc main replaced it with std/jsondoc, and
# with FPR_HOME set Sol resolves sol/lib/... under $FPR_HOME, so qos keeps its
# own copy and imports it by relative path. Changed only so the safety check
# accepts it outside the toolchain's trusted sol/lib: the parser's loops carry
# measures (index walks) or fuel (the value and string groups, sized so valid
# input never runs out), and render/pretty walk the tree structurally.
# Since 1 December 2026 a number with a fraction or an exponent is JReal with
# its text, as std/jsondoc holds it: Try.parseNum, which read it into JNum's
# Int, answers Err for one from fprisc b9a7d5f1 on.
# json.sol -- JSON as a VALUE.  parse : String -> Result Json, render /
# pretty : Json -> String, and the accessors that make "read, reshape,
# write back" one railway pipeline:
#
#   J.parse text |>? J.path ["user", "name"] |>? J.text
#
# Numbers: an integer is `JNum` with its exact Int; a number written with a
# fraction or an exponent is `JReal` with its source text, so it renders as it
# was read. One whose value is not finite (1e999) is rejected. Duplicate object keys are retained
# in input order; get returns the first occurrence. Parsing is whole-document,
# with configurable admission before tree construction. Unicode escapes combine pairs;
# strings reject raw controls and isolated surrogates. Render escapes controls.

Json = Type (JNull | JBool Bool | JNum Int | JReal String | JStr String
           | JArr (List Json) | JObj (List (String, Json))).

# ---- parse (recursive descent; i is a 0-based cursor; peek past the end = 0)

Limits = Type (Limits Int Int Int Int).
# UTF-8 source bytes, container depth, items per container, decoded string bytes.
defaultLimits = Limits 16777216 128 100000 1048576.
parse s = parseWith defaultLimits s.
parseWith limits s = case limits of Limits input depth items field ->
  Format.json input depth items field s |>? (fn u -> parseRaw s).
# One JSON value per input line; LF/CRLF count toward the source byte budget.
parseLineWith limits bytes = Utf8.decode bytes |>? (parseWith limits).

parseRaw s = value s (ws s 0) (2 * String.len s + 4) |>? (fn r -> (v, i) = r;
  case ws s i >= String.len s of
    True -> Ok v
  | False -> Err "json: trailing characters at {i}").

peek s i = case i >= String.len s of True -> 0 | False -> String.at s i.
ws s i = wsGo s i (String.len s - i).
wsGo : _ -> Int -> (rem : Int | measure rem) -> Int .
wsGo s i rem = if rem <= 0 then i else if String.isSpace (peek s i) then wsGo s (i + 1) (rem - 1) else i.

# f: fuel for the value/array/object group, one per call; every call
# consumes input first, so 2 * length + 4 never runs out on valid input
value : _ -> Int -> (f : Int | measure f) -> _ .
value s i f = if f <= 0 then Err "json: nesting fuel exhausted at {i}" else case peek s i of
    123 -> object s (ws s (i + 1)) [] (f - 1)                              # {
  | 91 -> array s (ws s (i + 1)) [] (f - 1)                                # [
  | 34 -> string s (i + 1) "" |> mapOk (fn r -> (t, j) = r; (JStr t, j))   # "
  | 0 -> Err "json: unexpected end of input"
  | _ -> literal s i.

literal s i = case String.sub s i 4 == "true" of
    True -> Ok (JBool True, i + 4)
  | False -> (case String.sub s i 5 == "false" of
      True -> Ok (JBool False, i + 5)
    | False -> (case String.sub s i 4 == "null" of
        True -> Ok (JNull, i + 4)
      | False -> number s i)).

# JSON number grammar, independent of the more permissive Numeric reader.
isDigit c = and (c >= 48) (c <= 57).
digits s i = digitsGo s i (String.len s - i).
digitsGo : _ -> Int -> (rem : Int | measure rem) -> Int .
digitsGo s i rem = if rem <= 0 then i else if isDigit (peek s i) then digitsGo s (i + 1) (rem - 1) else i.
number s i =
  start = case peek s i == 45 of True -> i + 1 | False -> i;
  integerEnd s start |>? (fn whole -> fractionEnd s whole |>? (exponentEnd s) |>? (fn j ->
    t = String.slice s i j;
    case j == whole of
      True -> Try.parseInt t |>? (fn n -> Ok (JNum n, j))
    | False -> (case Try.parseF64 t of
        Ok x -> (case finite x of True -> Ok (JReal t, j) | False -> Err "json: number out of range at {i}")
      | Err why -> Err "json: number out of range at {i}"))).
integerEnd s i = case peek s i of
    48 -> (case isDigit (peek s (i + 1)) of True -> Err "json: leading zero at {i}" | False -> Ok (i + 1))
  | c -> (case and (c >= 49) (c <= 57) of True -> Ok (digits s (i + 1)) | False -> Err "json: expected digit at {i}").
fractionEnd s i = case peek s i == 46 of
    False -> Ok i
  | True -> (case isDigit (peek s (i + 1)) of True -> Ok (digits s (i + 1)) | False -> Err "json: expected fraction at {i}").
exponentEnd s i = case or (peek s i == 101) (peek s i == 69) of
    False -> Ok i
  | True -> j = case or (peek s (i + 1) == 43) (peek s (i + 1) == 45) of True -> i + 2 | False -> i + 1;
            case isDigit (peek s j) of True -> Ok (digits s j) | False -> Err "json: expected exponent at {j}".
finite x = s = String.lower (F64.str x); not (or (String.contains "inf" s) (String.contains "nan" s)).

# Accumulate pieces in reverse; join once instead of copying a growing prefix.
# g: fuel for the string group, one per call; each call consumes at least
# one character, so length - i + 1 never runs out
string s i acc = stringParts s i [acc] (String.len s - i + 1).
stringParts : _ -> Int -> _ -> (g : Int | measure g) -> _ .
stringParts s i parts g =
  if g <= 0 then Err "json: unterminated string"
  else if i >= String.len s then Err "json: unterminated string"
  else case peek s i of
      34 -> Ok (String.join "" (List.rev parts), i + 1)
    | 92 -> escapeParts s (i + 1) parts (g - 1)
    | c ->
        if or (c < 32) (and (c >= 55296) (c <= 57343)) then Err "json: invalid string character at {i}"
        else stringParts s (i + 1) (String.fromCode c :: parts) (g - 1).
escapeParts : _ -> Int -> _ -> (g : Int | measure g) -> _ .
escapeParts s i parts g = if g <= 0 then Err "json: unterminated string" else case peek s i of
    110 -> stringParts s (i + 1) ("\n" :: parts) (g - 1)
  | 116 -> stringParts s (i + 1) ("\t" :: parts) (g - 1)
  | 114 -> stringParts s (i + 1) ("\r" :: parts) (g - 1)
  | 98 -> stringParts s (i + 1) (String.fromCode 8 :: parts) (g - 1)
  | 102 -> stringParts s (i + 1) (String.fromCode 12 :: parts) (g - 1)
  | 34 -> stringParts s (i + 1) ("\"" :: parts) (g - 1)
  | 92 -> stringParts s (i + 1) ("\\" :: parts) (g - 1)
  | 47 -> stringParts s (i + 1) ("/" :: parts) (g - 1)
  | 117 -> (case hex4 s (i + 1) 0 0 of
        Ok cp -> unicodeEscape s i parts cp (g - 1)
      | Err e -> Err e)
  | _ -> Err "json: unknown or incomplete escape at {i}".
unicodeEscape : _ -> Int -> _ -> Int -> (g : Int | measure g) -> _ .
unicodeEscape s i parts cp g =
  if g <= 0 then Err "json: unterminated string"
  else if and (cp >= 55296) (cp <= 56319) then
    if not (and (peek s (i + 5) == 92) (peek s (i + 6) == 117)) then Err "json: missing low surrogate at {i}"
    else case hex4 s (i + 7) 0 0 of
        Err e -> Err e
      | Ok low ->
          if not (and (low >= 56320) (low <= 57343)) then Err "json: invalid low surrogate at {i}"
          else stringParts s (i + 11) (String.fromCode (65536 + (cp - 55296) * 1024 + low - 56320) :: parts) (g - 1)
  else if and (cp >= 56320) (cp <= 57343) then Err "json: unpaired low surrogate at {i}"
  else stringParts s (i + 5) (String.fromCode cp :: parts) (g - 1).
hex4 : _ -> Int -> (n : Int | measure (4 - n)) -> Int -> _ .
hex4 s i n acc =
  if n >= 4 then Ok acc
  else case hexDigit (peek s i) of
      Err e -> Err e
    | Ok d -> hex4 s (i + 1) (n + 1) (acc * 16 + d).
hexDigit c = k = String.find c "0123456789abcdefABCDEF";
  case k < 0 of
    True -> Err "json: bad \\u escape"
  | False -> Ok (case k > 15 of True -> k - 6 | False -> k).
array : _ -> Int -> _ -> (f : Int | measure f) -> _ .
array s i acc f =
  if f <= 0 then Err "json: nesting fuel exhausted at {i}"
  else if and (acc == []) (peek s i == 93) then Ok (JArr [], i + 1)
  else case value s i (f - 1) of
      Err e -> Err e
    | Ok r -> (v, j) = r; k = ws s j;
        case peek s k of
          44 -> array s (ws s (k + 1)) (v :: acc) (f - 1)
        | 93 -> Ok (JArr (List.rev (v :: acc)), k + 1)
        | _ -> Err "json: expected ',' or ']' at {k}".

object : _ -> Int -> _ -> (f : Int | measure f) -> _ .
object s i acc f =
  if f <= 0 then Err "json: nesting fuel exhausted at {i}"
  else if and (acc == []) (peek s i == 125) then Ok (JObj [], i + 1)
  else if peek s i != 34 then Err "json: expected a key at {i}"
  else case string s (i + 1) "" of
      Err e -> Err e
    | Ok r -> (k, j) = r; j2 = ws s j;
        if peek s j2 != 58 then Err "json: expected ':' at {j2}"
        else case value s (ws s (j2 + 1)) (f - 1) of
            Err e -> Err e
          | Ok r2 -> (v, j3) = r2; j4 = ws s j3;
              case peek s j4 of
                44 -> object s (ws s (j4 + 1)) ((k, v) :: acc) (f - 1)
              | 125 -> Ok (JObj (List.rev ((k, v) :: acc)), j4 + 1)
              | _ -> Err "json: expected ',' or '}' at {j4}".

# ---- render ------------------------------------------------------------------

render : (j : Json | measure j) -> String .
render j = case j of
    JNull -> "null"
  | JBool True -> "true"
  | JBool False -> "false"
  | JNum n -> "{n}"
  | JReal t -> t
  | JStr t -> quote t
  | JArr xs -> "[{String.join "," (renderItems xs)}]"
  | JObj kvs -> "\{{String.join "," (renderFields kvs)}\}".
renderItems : (xs : List Json | measure xs) -> List String .
renderItems xs = case xs of
    [] -> []
  | x :: rest -> render x :: renderItems rest.
renderFields : (kvs : List (String, Json) | measure kvs) -> List String .
renderFields kvs = case kvs of
    [] -> []
  | (k, v) :: rest -> "{quote k}:{render v}" :: renderFields rest.

quote t = "\"{String.join "" (List.map quoteCode (String.codes t))}\"".
quoteCode c = case c of
    34 -> "\\\""
  | 92 -> "\\\\"
  | _ -> (case c < 32 of
      True -> "\\u00{hexCode (c / 16)}{hexCode (c % 16)}"
    | False -> (case and (c >= 55296) (c <= 57343) of
        True -> error "json: cannot render surrogate code point"
      | False -> String.fromCode c)).
hexCode n = String.sub "0123456789abcdef" n 1.

# two-space indentation; empty containers and scalars stay inline
pretty j = prettyAt "" j.
prettyAt : String -> (j : Json | measure j) -> String .
prettyAt ind j = case j of
    JArr xs -> (case xs of [] -> render j | _ -> "[\n{lines ind (prettyItems "{ind}  " xs)}\n{ind}]")
  | JObj kvs -> (case kvs of [] -> render j | _ -> "\{\n{lines ind (prettyFields "{ind}  " kvs)}\n{ind}\}")
  | _ -> render j.
prettyItems : String -> (xs : List Json | measure xs) -> List String .
prettyItems ind xs = case xs of
    [] -> []
  | x :: rest -> prettyAt ind x :: prettyItems ind rest.
prettyFields : String -> (kvs : List (String, Json) | measure kvs) -> List String .
prettyFields ind kvs = case kvs of
    [] -> []
  | (k, v) :: rest -> "{quote k}: {prettyAt ind v}" :: prettyFields ind rest.
lines ind xs = String.join ",\n" (List.map (fn x -> "{ind}  {x}") xs).

# ---- accessors: every one is a railway step ----------------------------------

get k j = case j of
    JObj kvs -> (case List.filter (fn p -> (k2, _) = p; k2 == k) kvs of
      (_, v) :: _ -> Ok v
    | [] -> Err "json: no key '{k}'")
  | _ -> Err "json: not an object".
path ks j = List.fold (fn r k -> r |>? get k) (Ok j) ks.
at i j = case j of
    JArr xs -> (case and (i >= 0) (i < List.len xs) of True -> Ok (xs ! i) | False -> Err "json: index {i} out of range")
  | _ -> Err "json: not an array".
num j = case j of JNum n -> Ok n | JReal t -> Err "json: not an integer: {t}" | _ -> Err "json: not a number".
# the number's text, whole or not (Try.parseF64 reads it)
real j = case j of JNum n -> Ok "{n}" | JReal t -> Ok t | _ -> Err "json: not a number".
text j = case j of JStr t -> Ok t | _ -> Err "json: not a string".
bool j = case j of JBool b -> Ok b | _ -> Err "json: not a boolean".
items j = case j of JArr xs -> Ok xs | _ -> Err "json: not an array".
fields j = case j of JObj kvs -> Ok kvs | _ -> Err "json: not an object".

# ---- reshaping: pure, order-preserving --------------------------------------

# upsert a key (a new key goes last)
set k v j = case j of
    JObj kvs -> JObj (case List.has k (List.map (fn p -> (k2, _) = p; k2) kvs) of
      True -> List.map (fn p -> (k2, v2) = p; case k2 == k of True -> (k, v) | False -> (k2, v2)) kvs
    | False -> kvs + [(k, v)])
  | _ -> j.
without k j = case j of
    JObj kvs -> JObj (List.filter (fn p -> (k2, _) = p; k2 != k) kvs)
  | _ -> j.
rename old new j = case j of
    JObj kvs -> JObj (List.map (fn p -> (k, v) = p; case k == old of True -> (new, v) | False -> (k, v)) kvs)
  | _ -> j.
mapItems f j = case j of JArr xs -> JArr (List.map f xs) | _ -> j.
filterItems p j = case j of JArr xs -> JArr (List.filter p xs) | _ -> j.

# ---- lifting plain values ----------------------------------------------------

nums xs = JArr (List.map (fn n -> JNum n) xs).
strs xs = JArr (List.map (fn t -> JStr t) xs).
# an association list of strings -> object of strings (the CSV record shape)
ofRecord kvs = JObj (List.map (fn p -> (k, v) = p; (k, JStr v)) kvs).
