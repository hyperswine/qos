# Replay the 1024x600 desktop checks against an already booted test kernel.
# Each step opens its own QLink session. Stop on the first missing observation.
# See docs/2026-12-24-SPECTRE-MPU-SD-DESKTOP.md for the two starting states.
B = use "sol/lib/build".

# The retained-test kernel gives Files a synthetic 24-row directory.
retained = [
  ("Launch Clock and Files", 60, [
    "delay","1500","move","860","330","delay","500","move","940","520",
    "delay","500","move","500","340","delay","800",
    "click","46","115","expect","live=1 geometry=3","155","delay","1500",
    "click","46","182","expect","rows first","175","delay","1800"]),
  ("Jump to the last and first rows twice", 60, [
    "delay","450","key","107","expect","rows last","80",
    "delay","600","key","102","expect","rows first","80",
    "delay","750","key","107","expect","rows last","80",
    "delay","600","key","102","expect","rows first","80","delay","1400"]),
  ("Raise, move and widen Clock", 60, [
    "delay","500","drag","250","90","302","111","expect","geometry=31","105",
    "delay","1600","drag","731","472","775","504","expect","geometry=63","105","delay","1800"]),
  ("Move Files out and back", 30, [
    "delay","650","drag","154","125","334","161","expect","headers 164,93,617 328,144,573","75",
    "delay","2000","drag","430","164","250","128","expect","headers 164,93,617 148,108,573","75","delay","2700"])
].

# Only on explicit request. Main checkpoints the windows in the SD journal.
terra = [
  ("Launch Terra II Classic and request its F9 preview", 60, [
    "delay","650","click","46","249","expect","ready=True","150",
    "delay","550","key","67","expect","preview requested=0 actual=0 groups=9","75","delay","2600"])
].

# The handoff-test kernel reads Notes and Readme from the installed pack.
handoff = [
  ("Start Clock and record lap one", 60, [
    "delay","1200","move","850","340","delay","400",
    "click","46","115","expect","live=1 geometry=3","85",
    "delay","750","key","57","delay","600","key","38","expect","live=3 geometry=3","85","delay","1600"]),
  ("Select and preview Readme", 30, [
    "delay","500","click","46","182","expect","live=7 geometry=7","85",
    "delay","800","key","108","delay","800","key","57","expect","live=15 geometry=7","85","delay","1600"]),
  ("Move and widen Clock, then record lap two", 30, [
    "delay","500","drag","250","90","302","111","expect","live=15 geometry=31","85",
    "delay","1100","drag","731","472","775","504","expect","live=31 geometry=63","85",
    "delay","1100","key","38","expect","live=63 geometry=63","85","delay","1600"]),
  ("Refocus Files and return to the listing", 30, [
    "delay","500","click","154","125","delay","950","key","14","expect","live=127 geometry=63","85","delay","1600"]),
  # The newline after 617 requires Clock to be the only visible title bar.
  ("Minimize, restore and move Files", 30, [
    "delay","900","click","696","133","expect","headers 164,93,617\n","65",
    "delay","900","click","593","565","expect","headers 164,93,617 148,108,573","65",
    "delay","1100","drag","250","129","500","167","expect","headers 164,93,617 398,146,573","65","delay","1800"])
].

replay host port steps =
  List.fold (fn u step ->
    (name,wait,ops) = step;
    _ = print name;
    _ = B.command ([host,"script",port,"--spectre-mpu","--wait","{wait}"] + ops);
    sleepMs 1000) Unit steps.

>! case args Unit of
    [host,port,"retained-test"] -> replay host port retained
  | [host,port,"handoff-test"] -> replay host port handoff
  | [host,port,"terra-preview"] -> replay host port terra
  | _ -> error "usage: replay-spectre-mpu.sol QHOST PORT retained-test|handoff-test|terra-preview".
