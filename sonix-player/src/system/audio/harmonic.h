#ifndef HARMONIC_H
#define HARMONIC_H

#include <stdbool.h>
#include <stdint.h>

// ---------------------------------------------------------------------------
// Harmonic Controller
// ---------------------------------------------------------------------------
//
// Adds a touch of even-order (mostly 2nd) harmonic distortion, the warmth a
// valve stage or a single-ended amplifier gives. It is HiBy's own effect, which
// the stock R1 firmware carries but never shows; this is the same algorithm in
// C, at the strength the Hiby-R1-Mod settled on after listening.
//
// How it works, in one line: the negative half of the waveform is turned down
// a little and the positive half is left alone. That lopsidedness is what makes
// the 2nd harmonic. The amount is the level, 0..255:
//
//     negative samples *= (1024 - level) / 1024
//
//   level  64 -> about 1.4 % 2nd harmonic (subtle)
//   level 128 -> about 2.8 %
//   level 255 -> about 6 %  (plainly coloured)
//
// Turning down one half also moves the waveform's average up with the music's
// loudness, a slow wobble around zero the ear does not hear but a directly
// driven headphone does see. A DC blocker (a ~3 Hz high-pass) runs right after
// the shaper to take it out. Both run only while the effect is on and the level
// is above 0; off, the samples go through untouched.
//
// Runs last in the playback chain, after balance (audio.c), never in
// bit-perfect mode and never on DSD/DoP, and also on audio received from a
// phone over Bluetooth (btreceiver.c).
//
// Saved as [harmonic] enabled and level. Loaded on first use.

#define HARMONIC_LEVEL_MIN 0
#define HARMONIC_LEVEL_MAX 255
#define HARMONIC_LEVEL_STEP 1
#define HARMONIC_LEVEL_DEFAULT 64

void harmonic_set_enabled(bool enabled); // saved to config
bool harmonic_get_enabled(void);
void harmonic_set_level(int level); // clamped to 0..255, saved to config
int harmonic_get_level(void);

// The 2nd harmonic a level adds to a full-scale sine, in hundredths of a
// percent (136 = 1.36 %). For the settings page.
int harmonic_level_h2_hundredths(int level);

// Clears the DC blocker's memory, for a new stream that has nothing to do with
// the last one.
void harmonic_reset(void);

// In place on interleaved PCM, audio thread only. A no-op when off, at level 0
// or on anything that is not one or two channels.
void harmonic_process(short *frames, int frame_count, int channels, int sample_rate);
void harmonic_process_s32(int32_t *frames, int frame_count, int channels, int sample_rate);

#endif // HARMONIC_H
