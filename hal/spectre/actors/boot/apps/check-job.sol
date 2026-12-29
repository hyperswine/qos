# A looping app as a background job: progress, busy, stop, slot reuse.
#
#   sol check-job.sol      in the directory holding spin.sxa (apps/hello.sxa installed)
U = use "../board-lib".
B = use "sol/lib/build".
check line row = U.expectRow 12 line row.
yields u = U.yieldsIn (U.loose 12 "status").
>! here = B.query ["/bin/pwd","-P"];
  name = "apps/spin.sxa";
  _ = U.wake 12 >>
      U.install 60 name (String.trim (readPath "{here}/spin.sxa")) >>
      check "run {name}" "started";
  a = yields Unit;
  _ = check "cat notes/spectre.txt" "hello from Spectre" >>
      check "run apps/hello.sxa" "run: busy";
  b = yields Unit;
  U.ensure "the job did not progress: {a} then {b}" (b > a) >>
  check "stop" "stopped" >>
  check "status" "stopped" >>
  check "stop" "no running app" >>
  check "run apps/hello.sxa" "started" >>
  U.sleepFor 100 >>
  check "status" "exit 42" >>
  check "cat notes/spectre.txt" "hello from Spectre" >>
  check "run {name}" "started" >>
  U.ensure "the restarted job did not progress" (yields Unit > 0) >>
  check "stop" "stopped" >>
  print "PASS {a} {b}".
