# Main shell profiles for desktop, mobile and embedded displays

Proposed 18 December 2026. Extends the [Main HUD intent](2026-12-14-MAIN-GUI-SHELL-HUD-INTENT.md). The desktop HUD is an existing implementation. Mobile and embedded are opt-in prototypes. See the implementation checkpoint below.

![Three device studies](../assets/brand/mockups/QOS-HUD-Overview.webp)

## Scope and decision

Keep one launcher catalogue and one owner for running app sessions. Give each surface its own layout, input routing and view. Preserve Home and F2 while developing this. A small desktop window must remain usable as a desktop and resizing must never launch an app or switch identity.

Today `external/qos-guishell/src/guishell.fpr` owns input routing and executes commands. Its sibling `hud.fpr` handles windows and chrome. QOS `programs/mods/shelllayout.fpr` supplies geometry. Below 480 wide or 360 high, compact HUD hides shortcuts and Recents. That leaves no mobile launcher. The current shell has neither a sensor source nor an embedded view.

Introduce a surface choice (Desktop, Mobile, Panel) separate from the signed-in profile. Select it at startup through Main configuration, defaulting to Desktop. For development, expose the other two through a preview menu with an explicit return action. Route cancel and focus loss before changing surfaces. Keep window IDs, tab sessions and desktop bounds intact. Restore focus and send the selected app its new content dimensions before showing its frame. Keep user-specific history separate from the live window list.

## D1. Desktop

Use the [desktop](../assets/brand/mockups/QOS-HUD-Desktop.svg), [app chrome](../assets/brand/mockups/QOS-HUD-Browser-and-Editor.svg) and [action row](../assets/brand/mockups/QOS-HUD-Window-Actions.svg) studies.

- Reserve the corners for system status and connectivity. Keep pinned apps left, Recents right and a bottom Open switcher for live and minimized windows. Clearing history must leave Open intact.
- Share layout rectangles between hit testing and rendering. Keep minus stationary during the 430 ms reveal. Support Ctrl, F10 and a touch action menu. Provide persistent controls and a plain background option.
- Start with two lazy sessions for Editor and Files. Next, have apps publish stable tab IDs, short document or directory names, dirty state and a close result. A cancelled close keeps the window and all its tabs. Explicit New Window needs a separate recovery namespace. Files is a directory browser, not the web browser depicted in the study.
- Render the Interlock and starless Dust Mesh from the [brand sources](../assets/brand/README.md) as cached geometry. Verify the crossing gaps at small sizes. The current dark shapes are placeholders.

Gate at 1280 × 720 and 1920 × 1080. Drag, resize, minimize, restore from Recents, switch tabs and close. Verify unchanged actor IDs on restore, retained drafts and paths, no hit targets under overflow and no growth in actor count after repeated close cycles.

## M1. Touch launcher

Follow the [mobile study](../assets/brand/mockups/QOS-HUD-Mobile.svg). Lay out a transparent status area, a wide summary widget, a paged app grid and a bottom recent-app row above the safe inset. Start with a clock and a read-only sample greenhouse widget. Label sample values. Open one full-screen app at a time, keeping other sessions parked.

Use a single captured pointer. A horizontal drag beyond the gesture threshold cancels the pending icon tap. Commit one page on release. Provide page buttons, Back and Home so every action works without gestures. Use at least 44 logical units for touch targets. Back dismisses overlays before returning to Home. Defer edge gestures until the host provides safe insets and cancellation.

Gate at 390 × 844 and 844 × 390 with recorded pointer streams. Swipe across an icon without launching it, rotate during a drag, reopen an edited document, and reach the last app using buttons alone. A desktop preview can establish these behaviours. Verify touch latency, text entry and insets separately on hardware.

## P1. Read-only instrument panel

Use the [panel study](../assets/brand/mockups/QOS-Embedded-Interlock.svg) and [320 × 240 reference](../assets/brand/mockups/QOS-Embedded-Screen-320x240.svg). Render the mono badge, device name, large temperature and units, secondary measurements, status and a bounded trend line. Omit window chrome, launchers and background animation. Start with plain fill and allow the faint mesh only if readability holds.

Share the widget's sample model. A worker reads a configured QOS service URL and delivers timestamped values through the existing message path. Keep units and sample age explicit. Use a fixture first, cap history at 120 points and redraw only on a sample or freshness transition. After three missed intervals mark the value stale. Missing data shows a dash, never zero. Ignore out-of-order samples. No sensor writes or control actions.

Gate with normal, stale, absent and recovering traces. Inspect pixel bounds, contrast and memory over an hour. A 320 × 240 drawing proves layout only. Measure framebuffer, font, runtime memory and startup on the intended board before selecting full Main or a standalone view sharing the same renderer.

## Delivery and evidence

Land D1 first, then a deterministic preview harness, M1 and P1. Keep each selectable independently. Store fixture inputs, viewport, revision, rendered frames, event-to-frame timings and peak memory with each comparison. Compare desktop idle CPU and frame latency with the current HUD on the same host. Block default changes on lost state, unintended launches or inaccessible controls.

Open decisions include the target touch host, real telemetry service and sampling interval, panel memory budget and whether multiple windows per app are needed alongside tabs.

## Desktop implementation checkpoint, 18 December

Main now routes the two Editor and Files pills to separate sessions keyed by window and slot. A switch blurs the old app and launches the destination on first use. On return it resizes and refocuses the parked session. Closing the window stops both. Shortcuts and Recents raise the frontmost matching window, including minimized windows, or launch if none remains.

Rebuild Editor.qa with Main. The second Editor session uses the optional `appMainTab` entry and appends `.tab2` to the recovery path. An older Editor archive lacks this entry. Files uses its existing entry twice. Labels are fixed and tabs live for the lifetime of the window.

Local check on Apple M4, 1280 × 720, using QOS keyboard and pointer replay, a disposable Main disk and a framebuffer capture build of the GL host. The shell layout test passed. To repeat the interaction check:

1. Enter HUD with F2. Open Editor, type distinct text in each tab and alternate. Expect independent buffers.
2. Drag Editor by empty chrome, minimize on tab two and click Editor in Recents. Expect the same position, selected tab and contents.
3. Open Files. Enter /apps in the first tab and /home in the second. Switch twice and restore from Recents. Expect each path to persist.
4. Close Editor with its revealed close button. Reopen from Recents and visit both tabs. Expect separate recovered drafts.

These checks passed. They do not cover physical touch, sustained resource use or an embedded device.

## Profile preview implementation, 18 December

The current checkout provides all three surfaces in the Main shell. Rebuild Main and the six desktop applications together and seed a fresh test disk. Existing installed SDK images keep their packaged apps.

| Action | Control |
| --- | --- |
| Home to desktop and back | F2 |
| Desktop settings and preview menu | Click the Interlock and clock badge |
| Mobile preview | F3 in HUD |
| Panel preview | F4 in HUD or tap the mobile chart |
| Return to desktop | Desktop button or Escape from the preview home |
| Switch mobile pages | Swipe across an icon, arrows, Previous or Next |
| Landscape | Rotate in the mobile header |
| Return from a mobile app | Home or Escape |
| Toggle fixture and service | Mobile time, source card or panel status |

Dedicated Main entries can call `Shell.runSurface Profiles.Mobile 390 844` or `Shell.runSurface Profiles.Panel 320 240` with `Profiles = use "mods/shellprofiles".` The ordinary Main entry retains the launcher. Identity and surface selection are separate. Mobile previews use a centred viewport, reusing desktop actors, and restore their desktop content dimensions when leaving.

The shared palette is in `programs/mods/interlock.fpr`. The shell uses the Q11 starless facet geometry and two interrupted Interlock outlines in `shellart.fpr`. The HUD compensates for perspective per depth layer so its hit rectangles remain aligned. Editor and Files report labels through readable frame statuses. A plus marks a modified draft, including a parked draft. Confirm close a second time or press Escape to cancel. The app entries still provide two slots each.

### Telemetry contract

Sample mode is the default. Live mode uses the cancellable pane worker to read `/services/greenhouse/temperature` at most once every two seconds with an 800 ms deadline. A reading is two unsigned decimal fields separated by one space, with no newline. For example, `1720 236` means sequence 1720 and 23.6 degrees Celsius. The sequence is positive, strictly increasing and at most 15 digits. The second field is limited to 0–600 tenths. The most recent 120 readings are retained. Three missed intervals mark a reading stale. Before a valid reply the panel shows NO DATA. Switching source clears prior samples.

This is a read-only prototype. It does not install a sensor driver. The chart starts at 20–25 Celsius and expands to include the history. The numerical display keeps the measured value. Hardware touch, deployment on a constrained board, hour-long memory measurement and live sensor qualification are outstanding.

### Local verification

Tested on the M4 Portable GL host with a disposable six-app disk. Input used keyboard and pointer event FIFOs. A test-only host captured the scene framebuffer on demand. The ordinary host has no capture patch.

- 1280 × 720 and 1920 × 1080 desktop. Opened Clock, Disk, Editor, Files, Logs and Terminal together. Checked the Open island, six launcher targets, named tabs, window drag and unsaved close confirmation.
- Mobile. Swiped from the Editor icon to the second page without opening Editor. Launched Terminal, returned Home, switched to landscape and returned to desktop. Checked Editor input and tab selection in a 390 × 844 framebuffer.
- Panel. Rendered the fixture on a 320 × 240 framebuffer. Checked the missing-service state through the desktop preview. The stale and recovery transitions used deterministic test samples.
- Regression command from the QOS checkout, with the local compiler selected, is `sol tools/qbuild.sol pack tests/shelllayout.fpr --out build/profilelayout` followed by `qos/qosp --yes build/profilelayout/shelllayout.qa`. Expected output is `shelllayout: HOLDS`.

### Desktop sharpness

The desktop GL host keeps the window, pointer and layout in GLFW logical coordinates. Both GL passes rasterise into colour and depth attachments sized to the display framebuffer by default. The embedded EGL path retains its previous dimensions and shader. The desktop text pass uses the existing DejaVu Sans Bold distance atlas with a narrower, direction-independent smoothing band.

The desktop GL host uses up to 4× multisampling for overlays on an empty 2D scene, including Main. This smooths geometry such as rounded borders and icons. The resolve combines samples within each backing pixel before presentation and snapshots. Glyphs retain their existing distance-field shader. Games with a populated base scene and the embedded EGL path are unchanged.

Set `FPR_GFX_UI_MSAA=0` before launch to disable this additional colour and depth buffer. It is allocated on demand, recreated after a backing-size change and skipped above 8,294,400 backing pixels, when the hardware lacks multisampling or when the target is incomplete.

Set `FPR_GFX_RENDER_SCALE=1` for one pixel per logical unit or `FPR_GFX_RENDER_SCALE=2` for twice the logical width and height. Leave it unset for native backing resolution. This applies to the whole desktop GL host, including 3D apps. Doubling both dimensions quadruples the fragment count for full-screen passes. Oversized targets fall back to native or logical resolution within the 8192 per-axis limit. PPM snapshots use the actual render dimensions. The startup log reports logical, display and render sizes.

Local check on the M4 at a 1280 × 720 logical and physical window. Replayed F2, Files, Enter and Ctrl against the same shell and disk. Compared the original and revised text at 1280 × 720 with a 2560 × 1440 render reduced to the window size. The revised native version made small labels clearer. The 2× version also smoothed diagonal edges. Only the 1× display was physically available. The size-selection regression is in `tests/gfx-pixels.c`.

### Desktop interaction

- Right-click empty desktop space to choose Dust Mesh, Dust Mesh (Star) or Plain for this session. Escape dismisses the picker.
- In Files, select a file with the arrow keys and press Space or click Peek. Space returns to the same selection. Enter opens the file. Preview uses the existing namespace read and limits the displayed excerpt to 2,048 bytes.
- Terminal follows new output. Scroll up to read history. End, scrolling to the bottom or submitting a command resumes following.
- The shell requests a 16.67 ms frame interval. The GL host combines adjacent unread cursor motions while retaining button boundaries. Actual frame times depend on the workload and display.
- A GLFW close request becomes input kind 11. The shell handles it as quit, stops hosted sessions and runs Portable shutdown.
