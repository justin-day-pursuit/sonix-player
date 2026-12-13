#ifndef TONEGEN_H
#define TONEGEN_H

#include <stdbool.h>

// ---------------------------------------------------------------------------
// Test tones for the hearing check
// ---------------------------------------------------------------------------
//
// A soft beeping tone -- a quarter of a second on, a quarter off -- at one
// pitch, in one ear or both, at a level the setup page chooses. Beeps rather
// than a steady tone because a pulsing sound is much easier to notice at the
// edge of hearing, which is why hearing tests use them.
//
// It plays through the same "external source" door the metronome uses
// (audio.h): straight to whatever output is in use, the headphone socket,
// Bluetooth or a USB DAC, with NO equaliser or effect in the way. That matters:
// the check has to measure the listener and the device, not the settings.
// The volume is whatever the player's volume is set to.
//
// Music must not be playing: the page pauses it before starting. If a track is
// started while tones play, the tones stop and hand the output back.
//
// Each beep takes the level in force when it starts, so changing the level
// never clicks in the middle of a beep.

enum { TONE_EAR_LEFT = 0, TONE_EAR_RIGHT = 1, TONE_EAR_BOTH = 2 };

// Starts the thread that opens the output, and returns at once. False when it
// is already running or the thread cannot be made.
bool tonegen_start(void);

// Silences the tone, closes the output and waits for the thread. Safe to call
// when nothing is running.
void tonegen_stop(void);

// True once the output is open and beeps can be heard; false before that,
// after a stop, and when the output could not be opened (see failed).
bool tonegen_ready(void);
bool tonegen_failed(void);

// What to play. `level_tenths` is tenths of a dB below full scale (-600 is
// -60 dBFS), clamped to -1200..-60. `on` false keeps the output open but silent.
// Any thread.
void tonegen_set(int freq_hz, int ear, int level_tenths, bool on);

// How many beeps have started since tonegen_set() last changed the pitch or
// the ear, and the level of the latest one. The page raises the level one step
// per beep and, when the listener taps, records the level they heard.
int tonegen_beeps(void);
int tonegen_last_beep_level(void);

#endif /* TONEGEN_H */
