# Fresh HTTP/1.1 bursts. Match the status and expected body size on every
# transfer. Print connect, first byte and total seconds without storing pages.
# fpr sol tools/p4-bench.sol http://IP:6700/ 91857
B = use "sol/lib/build".
field name = "%" + String.fromCode 123 + name + String.fromCode 125.
format = String.join " " (List.map field ["http_code","size_download","time_connect","time_starttransfer","time_total"]) + "\\n".
burst url expected count =
  transfers = List.concat (List.map (fn i -> ["-o","/dev/null","--url",url]) (List.range 1 count));
  cmd = ["curl","-q","-sS","--parallel","--parallel-immediate","--http1.1","--noproxy","*","--max-time","25","-H","Connection: close","-w",format] + transfers;
  ProcessResult code out err = unwrap (Proc.runNow (ProcessSpec cmd "" [] "" 0));
  rows = List.filter (fn line -> line != "") (String.lines out);
  print "clients={count}\n{out}" >>
  (if code == 0 and List.len rows == count and List.all (fn row -> String.startsWith "200 {expected} " row) rows
   then B.command ["sleep","1.2"] else error "incomplete burst at {count} clients: {err}").
>! case args Unit of
    [url,expected] -> List.fold (fn prior n -> prior >> burst url expected n) Unit [1,2,4,8,16]
  | _ -> error "usage: p4-bench.sol http://IP:6700/ EXPECTED_BYTES".
