# Intent: Orchestrate staging, stripping, metadata emission, and archiving for the Pi4 compiler SDK.
# Neighbors: tools/pi4/compiler-sdk.sol, tools/pi4/compiler-sdk-package.sol.

J = use "../lib/json".
build qos fpr compiler sol kind qr fr work output scratch limit daemon arch glibc bootstrap =
  served = if daemon == "" then "" else "native";
  sdk = "{work}/sdk";
  tools = "{qos}/tools/pi4";
  roots = strings (query (List.concat [bootstrap,["{tools}/compiler-sdk-tools.sol",sdk,compiler,sol,daemon]]));
  child name argv = List.append ["{sdk}/bin/sol","{tools}/compiler-sdk-{name}.sol"] argv;
  provenance = unwrap (J.parse (query (child "revisions" [qos,qr,fpr,fr])) |>? J.items);
  case provenance of
    [q,f] ->
      (qRev,qDirty) = revision q;
      (fRev,fDirty) = revision f;
      _ = invoke (child "inputs" [qos,fpr,sdk,kind,"{work}/probe.toml",served]);
      invoke (child "package" (List.append [tools,sdk,compiler,arch,served,kind,glibc,qRev,fRev,qDirty,fDirty,output,scratch,limit] roots))
  | _ -> error "expected revisions for both SDK source trees".

# ---- Helpers ----

query argv =
  ProcessResult code out err = unwrap (Proc.runNow (ProcessSpec argv "" [] "" 0));
  if code == 0 then String.trim out else error "SDK command failed: {argv}: {err}".
invoke argv = case Proc.streamNow (ProcessSpec argv "" [] "" 0) of
    Ok 0 -> Unit | failed -> error "SDK command failed: {argv}: {failed}".
strings text = List.map (fn value -> unwrap (J.text value)) (unwrap (J.parse text |>? J.items)).
revision value = case value of
    J.JArr [J.JStr commit,dirty] -> (commit,J.render dirty)
  | _ -> error "invalid SDK revision result".

>! case args Unit of qos :: fpr :: compiler :: sol :: kind :: qr :: fr :: work :: output :: scratch :: limit :: daemon :: arch :: glibc :: bootstrap ->
    build qos fpr compiler sol kind qr fr work output scratch limit daemon arch glibc bootstrap
  | _ -> error "expected compiler SDK build parameters".
