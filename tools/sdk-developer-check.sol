# Intent: Exercise the installed SDK from scratch. Optional sibling directory holds
# unmodified qos-editor, qos-files and qos-terminal repositories.
K = use "sdk/sdk".

checkProject qos project id =
  _ = print (K.commandIn project [qos,"doctor","."]);
  _ = print (K.commandIn project [qos,"check"]);
  _ = print (K.commandIn project [qos,"build"]);
  inspected = K.commandIn project [qos,"inspect","build/{id}.qa","--json"];
  _ = K.check "incompatible {id}" (String.contains "\"compatible\":true" inspected);
  print (K.commandIn project [qos,"test","--seed","1984","--cases","128"]).

checkApp root qos work repos id =
  src = "{repos}/qos-{id}";
  project = "{work}/{id}";
  _ = K.mkdirs "{project}/tests";
  _ = K.copy "{src}/qos.toml" "{project}/qos.toml";
  _ = K.copyTree "{src}/src" "{project}/src";
  _ = K.copy "{root}/tests/sdk-apps/{id}.fpr" "{project}/tests/main.fpr";
  checkProject qos project id.

>! root = K.qosRoot;
  (prefix,apps) = case args Unit of
      [prefix] -> (prefix,[])
    | [prefix,repos] -> (prefix,[K.realpath repos])
    | _ -> error "usage: sol tools/sdk-developer-check.sol SDK_PREFIX [APP_REPOSITORIES]";
  qos = K.realpath "{prefix}/bin/qos";
  work = K.trimEnd (K.command ["/usr/bin/mktemp","-d","/tmp/qos-dev-check.XXXXXX"]);
  _ = print "SDK acceptance in {work}";
  _ = K.copyTree "{root}/tests/sdk-weather" "{work}/weather";
  _ = checkProject qos "{work}/weather" "weather";
  _ = List.map (fn repos -> List.map (checkApp root qos work repos) ["files","terminal","editor"]) apps;
  _ = K.command ["/bin/rm","-rf",work];
  print "SDK developer checks passed".
