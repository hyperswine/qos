# Intent: Generate .qa process and plugin TOML manifests from the public ABI and compiler sidecar.
# Owns: ABI capability/version extraction and manifest rendering for checkout/build scripts.
# Neighbors: tools/build-checkout-app.sol, tools/qa-pack.sol, programs/mods/manifest.fpr.

generate mode entry header sidecar policy dest id name version = generateWith mode entry header sidecar policy dest id name version "".
# A desktop app built from this tree declares the Main desktop contract it
# was compiled against (appwire's session, the shell's desktop API), as an
# SDK-built app does: no app is bundled with the SDK, so none is exempt.
desktop header sidecar dest id name session api =
  generateWith "plugin" "fpr_modtab" header sidecar "optional" dest id name "1" "desktopSession = \"{session}\"\ndesktopApi = \"{api}\"\n".

# ---- Helpers ----

# Generate process and plugin manifests from the public ABI and compiler sidecar.
major header =
  definitions = List.map String.words (String.lines (readPath header));
  case List.filter (fn words -> case words of "#define" :: "QOS_ABI_VERSION" :: _ -> True | _ -> False) definitions of
    ["#define" :: "QOS_ABI_VERSION" :: raw :: _] ->
      digits = (if String.endsWith "u" raw then String.sub raw 0 (String.len raw - 1) else raw);
      if and (digits != "") (List.all (fn c -> and (c >= 48) (c <= 57)) (String.codes digits)) then digits
      else error "invalid QOS_ABI_VERSION in {header}"
  | _ -> error "missing or ambiguous QOS_ABI_VERSION in {header}".
revision policy sidecar =
  if policy == "required" then String.trim (readPath sidecar) else
    case Try.exists sidecar of Ok True -> String.trim (readPath sidecar) | Ok False -> "0" | Err why -> error "cannot check {sidecar}: {why}".
generateWith mode entry header sidecar policy dest id name version extra =
  abi = major header; rev = revision policy sidecar;
  writePath dest "name = \"{name}\"\nid = \"{id}\"\nentry = \"{entry}\"\nversion = \"{version}\"\nloadMode = \"{mode}\"\nabi = \"{abi}.{rev}\"\n{extra}".

>! case args Unit of
    [header,sidecar,policy,dest,id,name,version] -> generate "process" "n/a" header sidecar policy dest id name version
  | ["plugin",header,sidecar,dest,id] -> generate "plugin" "fpr_modtab" header sidecar "optional" dest id id "1"
  | ["desktop",header,sidecar,dest,id,name,session,api] -> desktop header sidecar dest id name session api
  | _ -> error "usage: app-manifest.sol HEADER REVISION optional|required OUT ID NAME VERSION".
