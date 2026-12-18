# Intent: Build a Main Profile disk image storing desktop apps as ordinary files under /apps.
# Owns: disk sizing, app record packing, and QLog-seeded image assembly.
# Neighbors: tools/main-profile.sol, tools/qlog-seed.sol, tools/mkdisk.sol.

# desktop-disk.sol -- a Main disk whose apps are ordinary files under /apps.
#
#   sol tools/desktop-disk.sol create IMAGE SIZE_MIB
#   sol tools/desktop-disk.sol add IMAGE APP.qa [URL]
#
# `create` makes a new, empty QLOG v2 disk: no apps/index catalogue, no app
# records. It refuses an existing path. `add` appends one file to the disk's
# URL file system, as the running system's file actors store files: the
# record keyed by the file's URL holds its bytes, and the `sys/files` record
# gains "+URL" so the file is registered (and listed) at boot. URL defaults
# to /apps/<APP>.qa, the file name without its directory. Adding a URL the
# disk already holds replaces it: a tombstone first, so the file's replay is
# the new bytes alone. The superblock is written last; an interrupted add
# leaves the previous head, so the disk reads as it was.
#
# Close QOS before adding: this contributor tool takes no disk lock.
# (docs/2026-11-27-APPS-AS-FILES.md)
Seed = use "qlog-seed".
P = use "qlog-preserve".
K = use "sdk/sdk".

# A v3 slot: Valid generation head fields when its checksum holds.
Slot = Type (Valid Int Int (List String) | Invalid).
run : List String -> Unit .
run argv = case argv of
    ["create", image, size] -> create image (P.number size)
  | ["add", image, file] -> add image file (defaultUrl file)
  | ["add", image, file, url] -> add image file url
  | _ -> error usage.

# ---- Helpers ----

filesIndex = "sys/files".

create image mib =
  _ = K.check "disk size must be positive" (mib > 0);
  _ = K.check "{image} exists; create makes a new disk" (K.pathExists image == False);
  pages = mib * 256; limit = pages - pages / 8;
  scratch = tempDir "desktop-disk"; disk = "{scratch}/disk";
  _ = K.command ["dd","if=/dev/zero","of={disk}","bs=4096","count=0","seek={pages}"];
  header = "{scratch}/header";
  _ = K.writeText header "QLOG 1 v2 w0 c1 d{limit} s{limit} m0\n";
  _ = Seed.writeAt disk 0 header;
  _ = K.need (Fs.copyPublishNow disk image 65536 True);
  print "desktop-disk: created {image} ({mib} MiB, no apps)".

# QLOG's checksum: the 31-polynomial mod 1e9+7 from seed 7, never 0
checksum text = h = List.fold (fn acc c -> (acc * 31 + c) % 1000000007) 7 (String.codes text); if h == 0 then 1 else h.

pagesOf image = case String.words (K.command ["wc", "-c", image]) of
    n :: _ -> P.number n / 4096
  | _ -> error "{image}: unreadable size".
slot3 words = case words of
    ["QLOG", head, "v3", w, c, d, s, m, g, j, x] ->
      prefix = "QLOG {head} v3 {w} {c} {d} {s} {m} {g} {j}";
      if x == "x{checksum prefix}" then Valid (P.number (K.dropChars 1 g)) (P.number head) [w, c, d, s, m, j] else Invalid
  | _ -> Invalid.

# (head, data end, seal): seal NEWHEAD is the (page, text) that commits it.
# v2 (desktop-disk create, mkdisk) has one superblock at page 0. v3 (what a
# booted disk becomes) has two checksummed slots, page 0 and the last page;
# the newest valid one is current and the next generation goes to the slot
# its parity names, as tools/qos/disk.fpr appends.
superblock image = case P.header image 0 of
    "QLOG" :: head :: "v2" :: w :: c :: d :: rest ->
      tail = String.join " " ([w, c, d] + rest);
      (P.number head, P.number (K.dropChars 1 d), fn h -> (0, "QLOG {h} v2 {tail}\n"))
  | first ->
      pages = pagesOf image;
      chosen = case (slot3 first, slot3 (P.header image (pages - 1))) of
          (Valid ga ha fa, Valid gb hb fb) -> if gb > ga then (gb, hb, fb) else (ga, ha, fa)
        | (Valid ga ha fa, Invalid) -> (ga, ha, fa)
        | (Invalid, Valid gb hb fb) -> (gb, hb, fb)
        | _ -> error "{image}: no valid QLOG superblock (v2 or v3)";
      (g, head, fields) = chosen;
      (w, c, d, s, m, j) = case fields of [a, b, cc, dd, e, f] -> (a, b, cc, dd, e, f) | _ -> error "superblock fields";
      _ = K.check "{image}: a write or compaction is in flight (w/c/j); boot QOS once to recover it" (w == "w0" and c == "c1" and j == "j0");
      seal = fn h -> next = g + 1;
        prefix = "QLOG {h} v3 {w} {c} {d} {s} {m} g{next} {j}";
        (if next % 2 == 0 then 0 else pages - 1, "{prefix} x{checksum prefix}\n");
      (head, P.number (K.dropChars 1 d), seal).

# the URLs with a live record: a later QDEL forgets the URL
liveKeys : String -> Int -> Int -> List String -> (rem : Int | measure rem) -> List String .
liveKeys image pos head keys rem = if rem <= 0 then keys else if pos >= head then keys else case P.header image pos of
    tag :: pages :: _ :: key :: _ ->
      n = P.number pages;
      _ = K.check "{image}: bad record at page {pos}" (n >= 0 and pos + n + 1 <= head);
      next = (if tag == "QREC" then (if List.has key keys then keys else key :: keys)
              else if tag == "QDEL" then List.filter (fn k -> k != key) keys else keys);
      liveKeys image (pos + n + 1) head next (rem - 1)
  | _ -> error "{image}: unreadable record header at page {pos}".

validUrl url = String.startsWith "/" url and String.len url <= 3996 and List.all (fn c -> c > 32 and c < 127) (String.codes url).

defaultUrl file = "/apps/{K.baseName file}".

add : String -> String -> String -> Unit .
add image file url =
  _ = K.check "{file}: no such file" (K.isFile file);
  _ = K.check "invalid file URL: {url}" (validUrl url);
  _ = K.check "{url}: an app file is /apps/<Name>.qa" (String.startsWith "/apps/" url == False or K.suffix url == ".qa");
  (head, limit, seal) = superblock image;
  _ = K.check "{image}: bad superblock" (head >= 1 and limit >= head);
  live = liveKeys image 1 head [] (head - 1);
  _ = K.check "{image} still lists its apps in the apps/index catalogue (a disk made before 2026-11-27); create a new disk for app files" (List.has "apps/index" live == False);
  replacing = List.has url live;
  scratch = tempDir "desktop-disk";
  tomb = "{scratch}/tombstone";
  pos1 = (if replacing then
      _ = K.check "{image}: DATA partition full" (head + 1 <= limit);
      _ = K.writeText tomb "QDEL 0 0 {url} h7\n";
      _ = Seed.writeAt image head tomb;
      head + 1
    else head);
  pos2 = Seed.appendRecord scratch image limit pos1 (url, file);
  note = "{scratch}/files-note";
  _ = K.writeText note "+{url}\n";
  pos3 = (if replacing then pos2 else Seed.appendRecord scratch image limit pos2 (filesIndex, note));
  # the commit point: until this page is written the disk ends at the old head
  sb = "{scratch}/superblock";
  (at, text) = seal pos3;
  _ = K.writeText sb text;
  _ = Seed.writeAt image at sb;
  print "desktop-disk: {if replacing then "replaced" else "added"} {url} in {image} ({K.baseName file}, head={pos3})".

usage = "usage: desktop-disk.sol create IMAGE SIZE_MIB | add IMAGE APP.qa [URL]".

>! run (args Unit).
