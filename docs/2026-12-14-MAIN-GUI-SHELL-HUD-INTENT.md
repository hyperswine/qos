# Main GUI shell: desktop HUD mode

Intent: Make Main feel like a desktop first and leave most of each window to its content. This is a design proposal and brand kit. It does not change the shell, boot art, SDK or submodule pin.

[Mockups and brand assets](../assets/brand/README.md) · [Native Main intent](2026-12-06-NATIVE-MAIN-SHELL-AND-SERVER-INTENT.md)

## What Main should feel like

- Keep free-floating app windows and a few desktop shortcuts. No full-width top bar, bottom dock, or permanent window title bars in HUD mode.
- The system badge and clock sit at top left; connections and local status sit at bottom left. Interlock is the OS mark. The starless Dust Mesh is the initial wallpaper candidate: the geometry is still visible without a bright focal point behind the windows. Keep the original with its green star as an alternative, and use the existing animated Dust Mesh study for optional loading art with a still/reduced-motion form.
- The right-hand **Recents** is a bounded, ordered view of recently used apps and files, not a directory or pinned dock. Select a file through the usual namespace permission checks. Do not expose a label or path from another user/profile or from a grant that has been revoked. If these entries are persisted later, make the storage and clear action profile-scoped.
- The small bottom-centre **Open** island shows live windows, including minimized ones. Selecting one focuses or restores it; a closed or crashed window disappears. It does not list recently closed or pinned apps. Keep the existing Home/app launcher and recovery route during rollout.

## Window HUD

The controls are small translucent groups over the surface, with a local scrim and a visible focus ring when needed. The shell owns focus, ordering, movement, resize, minimize, maximize/restore and close. Apps own their menus, content and tab/document state. The shell may render app-provided controls, but should not infer tab state from pixels or invent a second document model.

| Position | Browser | Editor |
| --- | --- | --- |
| Upper left | App/site menu, Back, Forward | App menu, outline, save |
| Top centre | Current page tab plus nearby tabs without a tab strip | Current document plus nearby documents without a tab strip |
| Upper right | Just minus at rest | Same shell controls as Browser |

Use small separate tab pills, with a clear, non-colour-only current-tab cue. Collapse excess tabs into an overflow control before they collide with the window buttons. Keep the origin/address and security state discoverable from the Browser menu and keyboard, even without a permanent address bar. A conventional title bar/always-show-controls option should remain available for accessibility and apps that do not opt into HUD mode.

**Window actions:** By default, show only **−** at top right. Linger over it for about **430 ms** (a starting value to tune) or hold **Ctrl** in the focused window to reveal **×  □  −** in a single horizontal row. The two extra buttons appear to the **left**; minus never moves. A quick click on minus still minimizes. There is no radial menu. The revealed row stays open while the pointer moves across it. Moving away, releasing Ctrl, or Escape dismisses the relevant reveal; if both pointer and Ctrl are active, dismissal waits until neither is active, except Escape always closes it. Focus entering an action keeps it reachable until invocation or dismissal. Offer a named keyboard reveal and, if/when desktop HUD is used with touch, a clearly reachable touch path; hover is not the only way in.

Treat reveal and activation as separate events. A dwell carries the window ID and a generation so stale timers cannot reveal controls on a newly focused/replaced window. Do not raise a background window on hover alone. Discard dwell and pointer capture on focus loss, resize/cancel, minimize or destruction. If the row appears under a pointer that was already pressed, release must not invoke a new action. Forward Ctrl chords (such as Copy) to the app as normal and verify modifier down/up and focus loss reach the shell on each host. Do not overload the existing modifier-biased key codes or assume the current adapter exposes both transitions. Close is an app lifecycle request, not an unconditional kill; Editor must be able to guard unsaved work.

## Device-specific expressions

Use one Interlock geometry, not one layout. The mobile concept retains a transparent system status area, paged apps/widgets and a last-used row; it is not the desktop HUD scaled down. The embedded proof is a 320 × 240 readout with a one-ink badge and a faint starless mesh under high-contrast telemetry. Support a plain background and default to still art on constrained displays. Real mobile and sensor implementations are out of scope for the Main shell change.

## Where the work lands

[Main.toml](../profiles/Main.toml) and the [Main builder](../tools/main-profile.sol) remain the integration point. Main already pulls its graphical shell from the pinned [qos-guishell](https://github.com/hyperswine/qos-guishell) submodule. Implement the desktop shell changes in that repository, using the existing scene/input and app lifecycle protocols where they fit. Make any shared input or protocol changes in QOS deliberately; advance the submodule only after the standalone shell and built Main profile pass. No app archive format or app permission changes are required for the visual refresh.

1. **Portable chrome slice.** Put the optional HUD on one Browser window and one Editor window. Start with window bounds and the action-row state, then add app-specific controls and a second window. Route paint and hit testing through the same layout. Don't add an always-running paint loop just for dwell or the wallpaper.
2. **Shell surface.** Add independent desktop System and Connections HUDs, Open, wallpaper, and Recents. Keep bounded state and a clear fallback when a source (e.g. connection status) is unavailable. Preserve the existing launch path and compatibility for non-HUD apps.
3. **Native qualification.** Reuse Main's behavior and app identity when Native's framebuffer, input and service plumbing are ready. Separately qualify the Native target and its packages; do not assume Portable window behavior is proof of Native support.

## Acceptance

- In a fresh Portable Main profile, open the real Browser and Editor concurrently. Switch focus and tabs, drag and resize both windows, minimize and restore from Open, maximize and restore bounds, close a clean document, and cancel close on a dirty one. A failed or missing app must not strand Main or other windows.
- Check pointer dwell before and after the deadline, moving from minus left to either button, Ctrl down/up, Ctrl shortcuts inside Editor, Escape, and the keyboard-only path. Verify that resize, cancellation and focus change clear pending dwell/capture, and that hidden controls receive no input. Assert exactly one action per press/release. Extend the existing [shell layout and input tests](../tests/shelllayout.fpr) with the shared coordinates and run a real windowed session; headless tests alone are not a graphical acceptance test.
- At narrow and wide viewports, tabs never overlap the action row. Controls remain legible over light and dark content, tiny output is not padded with decorative chrome, and an opaque/reduced-motion alternative remains usable.
- Open and Recents stay distinct when switching, minimizing, closing, and crashing apps. Check privacy across a profile change and after revoking a file grant. A profile update must preserve user data and the existing recovery path.
