# One separately compiled app from the prompt, before and after a CPU reset.
#
#   sol check-app.sol      in the directory holding hello.sxa
U = use "../board-lib".
B = use "sol/lib/build".
ran = ["hello from a separately compiled FP-RISC app","exit 42"].
same line want = rows = U.command 18 line; U.ensure "{line}: expected {want}, got {rows}" (rows == want).
>! here = B.query ["/bin/pwd","-P"];
  name = "apps/hello.sxa";
  image = String.trim (readPath "{here}/hello.sxa");
  _ = U.wake 18;
  created = U.command 60 "create {name} {image}";
  U.ensure "create: {created}" (created == ["created {name}"] or created == ["already exists"]) >>
  same "cat {name}" [image] >>
  U.ensure "ls lacks {name}" (U.has name (U.command 18 "ls")) >>
  same "run {name}" ran >>
  same "run {name}" ran >>
  same "run notes/spectre.txt" ["run: invalid app or exit status"] >>
  same "cat notes/spectre.txt" ["hello from Spectre"] >>
  print (U.reset 18) >>
  same "run {name}" ran >>
  same "cat notes/spectre.txt" ["hello from Spectre"] >>
  print "PASS".
