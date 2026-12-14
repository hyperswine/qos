# QOS brand kit

Intent: Keep shared identity assets and the Main HUD visual references in one place. These are source assets, not runtime wiring or an automatic change to [the existing boot logo](../qos-boot-logo.svg).

## Interlock

Interlock (Q8B) is the QOS mark: two offset outlines thread through each other. Keep the crossing gaps open. Use the two-tone mark/wordmark at regular sizes; use the same one-ink glyph for small icons, QOS-targeted apps, and connectors. The badge is for places that call for a boxed app icon. The 16 px proofs are for small displays and status surfaces. `for-dark` means for a dark surface. The mono filenames name the ink colour (light ink for dark surfaces, dark ink for light surfaces).

- [Marks, outlined wordmarks, app badge and 16 px raster proofs](interlock/)
- [Dark-surface wordmark](interlock/qos-wordmark-for-dark.svg) · [Light-surface wordmark](interlock/qos-wordmark-for-light.svg)

## Dust Mesh

Both wallpaper variants use the same Q11 facet geometry. The starless version removes the large central green star; small geometric nodes remain. The desktop and mobile studies use the starless version. The embedded study uses a low-contrast crop under the readings, with a plain background as the fallback.

- [Starless wallpaper](dust-mesh/QOS-Dust-Mesh-starless.svg)
- [Original wallpaper with green star](dust-mesh/QOS-Dust-Mesh-original.svg)
- [Loading art](dust-mesh/Q11-Dust-Mesh-loading.svg) · [Still fallback](dust-mesh/Q11-Dust-Mesh-loading-still.svg). The motion is an indeterminate pulse, not a percentage. The animated SVG respects reduced motion.

## Main HUD studies

[Desktop at rest](mockups/QOS-HUD-Desktop.svg) · [Same-row controls revealed](mockups/QOS-HUD-Window-Actions.svg) · [Browser and Editor detail](mockups/QOS-HUD-Browser-and-Editor.svg) · [Mobile](mockups/QOS-HUD-Mobile.svg) · [Embedded](mockups/QOS-Embedded-Interlock.svg) · [320 × 240 proof](mockups/QOS-Embedded-Screen-320x240.svg)

![QOS desktop, mobile, and sensor display studies](mockups/QOS-HUD-Overview.webp)

The SVGs are editable concept references. In the desktop study, a dwell on minus or holding Ctrl shows close and maximize in the same row to its left. The [Main GUI shell intent](../../docs/2026-12-14-MAIN-GUI-SHELL-HUD-INTENT.md) states the input, focus and rollout requirements.
