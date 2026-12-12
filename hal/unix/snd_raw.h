/* Intent: Plain-C procedural synthesizer and looping MP3 music mixer interface
 * (hal/unix/snd_raw.c), dispatched through QOS Portable's HAL table.
 * Invariant: 24 soft-clipped mono 44.1 kHz s16 voices plus one looped MP3
 * channel mixed on a lazily started background thread; optional WAV dump via
 * FPR_SND_DUMP; silent no-op when neither device nor dump is open. */
#ifndef QOS_SND_RAW_H
#define QOS_SND_RAW_H

#include <stdint.h>

/* wave: 0 sine, 1 square, 2 triangle, 3 noise, 4 saw; f0..f1 Hz linear sweep;
 * ms duration; vol 0..1000; delay ms. Returns voice slot or -1 if dropped. */
int qos_snd_play(int64_t wave, int64_t f0, int64_t f1, int64_t ms, int64_t vol, int64_t delay);

/* Looping MP3 channel at vol/1000 (empty path or vol <= 0 stops it).
 * Returns 1 playing, 0 off, -1 not found / undecodable. */
int qos_snd_music(const char *path, int64_t vol);
void qos_snd_set_assets(const char *qa_path);

#endif
