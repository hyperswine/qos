# The SD storage actor on the board: sol run.sol storage.bin PORT
# Reads sector 131072, keeps a backup beside this run, WRITES a random test
# record there, reads it back before and after a CPU reset, and restores the
# original sector. The backup is spectre-sd-*/CID-131072.hex (the sector as hex).
R = use "../rom-lib".
B = use "sol/lib/build".
K = use "../../../../tools/sdk/sdk".
between open close text = at = String.indexOf open text;
  if at < 0 then error "missing {open} in {text}" else
    rest = String.slice text (at + String.len open) (String.len text);
    end = String.indexOf close rest;
    if end < 0 then error "unterminated {open}" else String.slice rest 0 end.
ready text = R.ensure "the actor did not end at READY: {String.slice text 0 150}" (String.endsWith "READY\n" text).
# upload and start; answers the card's CID
start image port = out = R.uart port ["upload",image,"45","1","expect","READY\n","12"];
  _ = ready out; _ = print (String.trim (String.slice out 0 (String.indexOf "\n" out)));
  cid = between "CID " "\n" out;
  R.ensure "malformed CID" (String.len cid == 32) >>
  cid.
readSector port = out = R.uart port ["send-hex","52","expect","READY\n","12"];
  _ = ready out;
  data = between "DATA " "\n" out;
  R.ensure "a sector is 512 bytes" (String.len data == 1024) >>
  data.
# 'W' and the sector as hex text
writeSector port data = out = R.uart port ["send-hex","57{hexOfText data}","expect","READY\n","12"];
  ready out >>
  R.ensure "the write was not acknowledged" (String.contains "WROTE\n" out).
hexDigit n = String.slice "0123456789abcdef" n (n + 1).
hexOfText text = String.join "" (List.map (fn c -> "{hexDigit (c / 16)}{hexDigit (c % 16)}") (String.codes text)).
>! case args Unit of
    [image, port] ->
      here = B.query ["/bin/pwd","-P"];
      cid = start image port;
      original = readSector port;
      dir = String.trim (K.command ["/usr/bin/mktemp","-d","{here}/spectre-sd-XXXXXX"]);
      path = "{dir}/{cid}-131072.hex";
      _ = K.writeText path original >>
          K.command ["/bin/sync"];
      record = "{hexOfText "QOS/Spectre reset test\n"}{String.trim (K.command ["/usr/bin/openssl","rand","-hex","489"])}";
      _ = R.ensure "the test record is not a different sector" (String.len record == 1024 and record != original) >>
          print "Backup: {path} test SHA256: {K.sha256Text record}" >>
          writeSector port record >>
          R.ensure "the record did not read back" (readSector port == record);
      _ = print "Write and immediate read OK; resetting CPU to ROM and reloading image";
      _ = R.ensure "another card answered after the reset" (start image port == cid);
      after = readSector port;
      _ = writeSector port original >>
          R.ensure "the original sector did not read back" (readSector port == original) >>
          print "Original sector restored and verified" >>
          R.ensure "the record did not survive the reset" (after == record);
      print "PASS: fresh actor read all 512 bytes after reset"
  | _ -> error "usage: sol run.sol storage.bin PORT".
