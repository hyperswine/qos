/* Intent: Plain-C evdev keyboard and pointer polling interface
 * (hal/unix/evdev_raw.c, hal/unix/mice_raw.c) using Linux struct input_event
 * wire records across real devices, FIFOs, replay files, and GLFW injection.
 * Invariant: explicit FPR_EVDEV=<path> disables live discovery and synthetic
 * injection for replay determinism; EV_KEY surfaces as kind 4 with modifier
 * bias (+1000 shift, +4000 ctrl, +8000 alt). */
#ifndef QOS_EVDEV_RAW_H
#define QOS_EVDEV_RAW_H

#include <stdint.h>

/* 1 = event delivered (kind=4, a=keycode, c=value); 0 = none pending */
int qos_evdev_poll(int64_t *kind, int64_t *a, int64_t *c);
/* Inject synthetic evdev key events from a windowing host; returns 0 (dropped)
 * when FPR_EVDEV names an explicit replay source. */
int qos_evdev_inject(unsigned code, int value);
/* Count of open evdev keyboard sources (opens on first call). */
int qos_evdev_sources(void);
/* Shared modifier-biasing decoder for native window events in arrival order. */
int qos_evdev_decode_key(unsigned short code, int value, int64_t *kind, int64_t *a, int64_t *c);
void qos_evdev_reset_modifiers(void);

/* Pointer tier (mice_raw.c): 1 = event delivered (kind 2/3/6/9/10). */
int qos_mice_poll(int64_t *kind, int64_t *a, int64_t *c);

#endif
