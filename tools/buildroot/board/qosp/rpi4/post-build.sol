#!/usr/bin/env sol
# Intent: Buildroot post-build hook for Raspberry Pi 4 QOS Portable images.
# Owns: provisioning permissions, kernel cmdline splash filtering, and Pi4 rootfs setup.
# Neighbors: tools/buildroot/board/qosp/post-build.sol, tools/buildroot/br.sol.

Unix = use "sol/lib/unix".
H = use "../post-build".
configure root =
  _ = fstab root >>
      List.map (privateMode root "-f" "0600") ["etc/wpa_supplicant.conf","etc/ssh/sshd_config","root/.ssh/authorized_keys"] >>
      List.map (privateMode root "-d" "0700") ["root","root/.ssh"];
  path = H.setting "BR2_CONFIG";
  config = if path == "" or not (H.testPath "-f" path) then [] else H.rows (H.readText path);
  table = "{root}/etc/inittab";
  _ = (if List.has "BR2_PACKAGE_QOSP_AUTOSTART=y" config then
    retained = List.filter (fn line -> not (String.startsWith "tty1::" line and String.endsWith "# HDMI console" line)) (H.rows (H.readText table));
    H.rewrite table (H.withConsole retained "tty2" "QOSP_RECOVERY_CONSOLE")
    else Unit);
  if List.has "BR2_PACKAGE_QOSP_BOOT_SPLASH=y" config then splash root else Unit.

# ---- Helpers ----

privateMode root kind mode name =
  path = "{root}/{name}";
  if not (H.testPath kind path) then Unit else
    if H.testPath "-L" path then error "Pi provisioning path is a symlink: {name}" else H.command ["chmod",mode,path].
keepArg token =
  port = (String.split 44 token) ! 0;
  digits = String.slice port 11 (String.len port);
  graphical = String.startsWith "console=tty" port and digits != "" and List.all (fn c -> c >= 48 and c <= 57) (String.codes digits);
  not (graphical or token == "quiet" or token == "logo.nologo" or
    List.any (fn prefix -> String.startsWith prefix token) ["loglevel=","vt.global_cursor_default=","consoleblank="]).
splash root =
  if not (H.testPath "-x" "{root}/usr/bin/qosp-splash" and H.testPath "-x" "{root}/etc/init.d/S12qosp-splash")
  then error "Pi splash selected but not installed; rebuild qosp before making the image" else
    cmdline = H.required "BINARIES_DIR" + "/rpi-firmware/cmdline.txt";
    words = String.words (String.replace "\n" " " (String.replace "\t" " " (H.readText cmdline)));
    flags = ["quiet","loglevel=3","logo.nologo","vt.global_cursor_default=0","consoleblank=0"];
    _ = H.rewrite cmdline (String.join " " (List.append (List.filter keepArg words) flags) + "\n") >>
        unwrap (Unix.mkdirParents "{root}/etc/default");
    defaults = "{root}/etc/default/qosp";
    _ = H.command ["touch",defaults];
    old = List.filter (fn line -> not (String.endsWith "# QOSP_BOOT_SPLASH" line)) (H.rows (H.readText defaults));
    H.rewrite defaults (H.linesText old + "export FPR_BOOT_SPLASH=1 # QOSP_BOOT_SPLASH\n").
# /data is the rest of the SD card (S05qosp-data makes it on the first boot);
# QOS state is bind-mounted from it so /var/lib/qosp stays a real directory.
# Until the first boot has made it, both lines fail and mount -a moves on.
dataMounts = ["# QOSP_DATA: the data partition and the QOS state on it (S05qosp-data)",
              "/dev/mmcblk0p3\t/data\t\text4\tdefaults,noatime\t0\t0",
              "/data/qosp\t/var/lib/qosp\tnone\tbind\t0\t0"].
fstab root =
  table = "{root}/etc/fstab";
  kept = List.filter (fn line -> not (List.has line dataMounts)) (H.rows (H.readText table));
  unwrap (Unix.mkdirParents "{root}/data") >>
  H.rewrite table (H.linesText (List.append kept dataMounts)).

>! case args Unit of target :: _ -> configure target | _ -> error "expected Buildroot target directory".
