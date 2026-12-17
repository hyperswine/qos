# Offline admission for a serial, single-hart FIFO server. A runtime
# envelope is a separate trusted input. Never infer service costs from
# sampled maxima, or silently charge zero for an unknown operation.
J = use "lib/json".

# Image and timing identity. Runtime includes scheduler and fuel policy.
Identity = Type (Target String String Int String).
# Capacity, maximum logical message, retained state and scratch per actor.
Limits = Type (Limits Int Int Int Int).
# Queue representation overhead, actor metadata, stack per actor, shared storage.
Storage = Type (Storage Int Int Int Int).
# One turn: receive + reply queue ops, two copies, switch/return,
# scheduler scan per actor, allocation/destruction, blocking/interference.
Service = Type (Service Int Int Int Int Int Int).
Envelope = Type (Envelope Identity String Int Limits Storage Service).
Verdict = Type (Refuse String | Fits Int Int Int).

field k obj = unwrap (J.get k obj).
number k obj = unwrap (J.num (field k obj)).
text k obj = unwrap (J.text (field k obj)).
validHash s = String.len s == 64 and List.all (fn c -> (c >= 48 and c <= 57) or (c >= 97 and c <= 102)) (String.codes s).
# Caller supplies the identity of the image and model being evaluated.
# Invalid JSON and absent fields stop the tool before any positive result.
admit report entry identity demand actors bytes deadline evidence =
  Target image manifest hz runtime = identity;
  if not (validHash image and validHash manifest and validHash runtime) or hz <= 0 then Refuse "missing identity"
  else if number "schema_version" report != 1 or text "image_blake3" report != image
       or text "manifest_blake3" report != manifest or number "clock_hz" report != hz then Refuse "target mismatch"
  else case List.filter (fn f -> text "name" f == entry) (unwrap (J.items (field "functions" report))) of
      [f] -> if text "verdict" f != "bounded" or List.len (unwrap (J.items (field "assumes" f))) != 0
             then Refuse "unproved application path"
             else compose entry (number "cycles" f) identity demand actors bytes deadline evidence
    | _ -> Refuse "missing or ambiguous entry".

compose entry cycles identity demand actors bytes deadline evidence = case evidence of
    None -> Refuse "missing runtime bounds"
  | Some (Envelope key function population certified storage service) ->
      if identity != key or entry != function then Refuse "stale service evidence"
      else if actors > population then Refuse "unqualified population"
      else price cycles demand actors bytes deadline certified storage service.

price cycles demand actors bytes deadline certified storage service =
  Limits slots message state scratch = demand;
  Limits maxSlots maxMessage maxState maxScratch = certified;
  Storage header metadata stack shared = storage;
  Service queue perByte dispatch scan release interference = service;
  if actors < 1 or slots < 1 or message < 1 or state < 0 or scratch < 0 then Refuse "invalid population or capacity"
  else if slots > maxSlots or message > maxMessage or state > maxState or scratch > maxScratch then Refuse "outside runtime envelope"
  else if not (List.all (fn n -> n > 0) [cycles, header, metadata, stack, shared, queue, perByte, dispatch, scan, release, interference])
       then Refuse "missing or invalid cost"
  else
    # Logical request and reply buffers are both reserved, even during dispatch.
    reserved = shared + actors * (metadata + stack + state + scratch + 2 * slots * (header + message));
    turn = cycles + 2 * (queue + message * perByte) + dispatch + actors * scan + release + interference;
    # Round robin, one request per actor per round. A request accepted
    # at the tail can wait at most slots rounds including its own turn.
    response = actors * slots * turn;
    if reserved > bytes then Refuse "storage exceeded"
    else if response > deadline then Refuse "deadline exceeded"
    else Fits turn response reserved.

# Closed fixed-slot qualification. Unlike the external service model,
# the priced root includes scheduling, reads, both updates and replies.
# The caller supplies the exact reviewed image and manifest identities.
closedRound report image manifest hz deadline =
  if not (validHash image and validHash manifest) or hz <= 0 then Refuse "missing identity"
  else if number "schema_version" report != 1 or text "image_blake3" report != image
       or text "manifest_blake3" report != manifest or number "clock_hz" report != hz then Refuse "target mismatch"
  else
    rows = unwrap (J.items (field "functions" report));
    one = closedCost "dispatch" rows;
    both = closedCost "roundBoth" rows;
    if one <= 0 or both <= 0 then Refuse "unproved application path"
    else if both > deadline or one > deadline then Refuse "deadline exceeded"
    else Fits one both 8.
closedCost name rows = case List.filter (fn f -> text "name" f == name) rows of
    [f] -> if text "verdict" f == "bounded" and List.len (unwrap (J.items (field "assumes" f))) == 0 then number "cycles" f else 0
  | _ -> 0.
