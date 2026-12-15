A = use "../../tools/turn-admission".
J = use "../../tools/lib/json".
K = use "../../tools/sdk/sdk".
expect actual wanted = if actual == wanted then Unit else error "admission: {actual} != {wanted}".
# Deliberately synthetic numbers test composition. They have no authority
# over any QOS runtime, and no deployment receipt is generated.
test report =
  image = A.text "image_blake3" report;
  manifest = A.text "manifest_blake3" report;
  key = A.Target image manifest (A.number "clock_hz" report) (K.sha256Text "qualification-only");
  limits = A.Limits 1 1 1 8;
  storage = A.Storage 8 64 512 100;
  service = A.Service 12 2 20 5 10 4;
  evidence = Some (A.Envelope key "turn" 2 limits storage service);
  run = fn request count bytes deadline ev -> A.admit report "turn" key request count bytes deadline ev;
  f = case unwrap (J.items (A.field "functions" report)) of [row] -> row | _ -> error "expected one function";
  cost = A.number "cycles" f;
  turn = cost + 72;
  bytes = 100 + 2 * (64 + 512 + 1 + 8 + 18);
  _ = expect (run limits 2 bytes (turn * 2) evidence) (A.Fits turn (turn * 2) bytes);
  _ = expect (run limits 1 bytes turn evidence) (A.Fits (turn - 5) (turn - 5) 703);
  _ = expect (run limits 2 bytes (turn * 2 - 1) evidence) (A.Refuse "deadline exceeded");
  _ = expect (run limits 2 (bytes - 1) (turn * 2) evidence) (A.Refuse "storage exceeded");
  _ = expect (run (A.Limits 1 2 1 8) 2 bytes 10000 evidence) (A.Refuse "outside runtime envelope");
  _ = expect (run (A.Limits 0 1 1 8) 2 bytes 10000 evidence) (A.Refuse "invalid population or capacity");
  _ = expect (run limits 2 bytes 10000 None) (A.Refuse "missing runtime bounds");
  _ = expect (run limits 3 bytes 10000 evidence) (A.Refuse "unqualified population");
  _ = expect (run limits 2 bytes 10000 (Some (A.Envelope key "turn" 2 limits storage (A.Service 12 2 20 5 0 4)))) (A.Refuse "missing or invalid cost");
  _ = expect (A.admit report "wrong" key limits 2 bytes 10000 evidence) (A.Refuse "missing or ambiguous entry");
  stale = A.Target image manifest (A.number "clock_hz" report) (K.sha256Text "other-fuel-policy");
  _ = expect (run limits 2 bytes 10000 (Some (A.Envelope stale "turn" 2 limits storage service))) (A.Refuse "stale service evidence");
  _ = print "application {cost} cycles, synthetic service tests passed";
  print "deployment refused: missing runtime bounds".
>! case args Unit of
    [path] -> test (unwrap (J.parse (K.readText path)))
  | _ -> error "expected path to fpr wcet JSON".
