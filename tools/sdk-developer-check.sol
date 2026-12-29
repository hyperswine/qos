# Intent: Exercise the installed SDK from scratch. Optional sibling directory holds
# unmodified qos-editor, qos-files and qos-terminal repositories.
K = use "sdk/sdk".

checkProject qos project id =
  print (K.commandIn project [qos,"doctor","."]);
  print (K.commandIn project [qos,"check"]);
  print (K.commandIn project [qos,"build"]);
  inspected = K.commandIn project [qos,"inspect","build/{id}.qa","--json"];
  K.check "incompatible {id}" (String.contains "\"compatible\":true" inspected) >>
  print (K.commandIn project [qos,"test","--seed","1984","--cases","128"]).

checkApp root qos work repos id =
  src = "{repos}/qos-{id}";
  project = "{work}/{id}";
  K.mkdirs "{project}/tests" >>
  K.copy "{src}/qos.toml" "{project}/qos.toml" >>
  K.copyTree "{src}/src" "{project}/src" >>
  K.copy "{root}/tests/sdk-apps/{id}.fpr" "{project}/tests/main.fpr" >>
  checkProject qos project id.

>! root = K.qosRoot;
  (prefix,apps) = case args Unit of
      [prefix] -> (prefix,[])
    | [prefix,repos] -> (prefix,[K.realpath repos])
    | _ -> error "usage: sol tools/sdk-developer-check.sol SDK_PREFIX [APP_REPOSITORIES]";
  qos = K.realpath "{prefix}/bin/qos";
  work = K.trimEnd (K.command ["/usr/bin/mktemp","-d","/tmp/qos-dev-check.XXXXXX"]);
  print "SDK acceptance in {work}";
  K.copyTree "{root}/tests/sdk-weather" "{work}/weather";
  checkProject qos "{work}/weather" "weather";
  List.map (fn repos -> List.map (checkApp root qos work repos) ["files","terminal","editor"]) apps >>
  K.command ["/bin/rm","-rf",work] >>
  print "SDK developer checks passed".
