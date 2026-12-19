# Folder-independent desktop builds (19 December 2026)

## What went wrong

Since the native `qos` command (ef1cfe8, SDK 0.3.0) and up to 0.9.4, `qos build` built one commit of a desktop app to different `.qa` bytes in different folders. The same folder always gave the same bytes. One example was qos-editor at e074c83. qos-distribution worked only because its releases were built in `~/.cache/qos-distribution/src/ID`, the folder that `disk.sol --from-source` rebuilds in.

## Cause

`qos build` generates an adapter, `build/.desktop-XXXXXX/entry.fpr`, from `tools/desktop-adapter.fpr.in`. The adapter imported the app as `App = use "<absolute entry path, without .fpr>"`. The adapter is the plugin's top module. Its content hash, which includes that `use` text and so the project's absolute path, is the module hash written in the image's `fpr_modtab` header. That header is the `sha` line where the archives first differed. In the compiled assembly, that one 32-hex string literal was the only difference. All units and symbols matched, and the app module's own hash (`b3:664cb…` for Clock) was the same in both folders. The path itself never appears in the image: only its hash does, which is why `strings` found nothing. The random `XXXXXX` work folder never mattered, because the adapter's text does not contain it.

The compiler is not at fault. It hashes the source text it is given. The fprisc pin is unchanged.

## Fix

`tools/qos/build.fpr` (`adapterEntry`) writes the `use` relative to the adapter: `../../` plus the entry's path inside the project. The adapter always sits two levels below the project root, and project.fpr has already checked that the entry is inside the root. The adapter's text, and so the image, now depends only on the project's contents.

`kind = "app"` (process) builds compile the entry module itself and were already folder-independent.

## Check

`sol tools/reproducible-build-check.sol [QOS]` builds a `qos new` desktop app and a small process app, each in two folders that differ in name and length, and requires byte-identical `.qa` files. CI runs it in the `portable-sdk` job against the staged SDK. With the released 0.9.4 `qos`, the desktop pair fails and the process pair passes. With this change, both pass.

Apps built with an earlier SDK keep their old hashes. Once an SDK with this fix is released, the qos-distribution README and release notes can call the builds reproducible again. Every pinned app's sha256 changes once when it is rebuilt with that SDK.
