#ifndef TONEGEN_H
#define TONEGEN_H

#include <stdbool.h>

// ---------------------------------------------------------------------------
// Test tones for the hearing check
// ---------------------------------------------------------------------------
//
// A soft beeping tone -- a quarter of a second on, then a random gap -- at one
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

// How many audible beeps have started since tonegen_set() last changed the
// pitch or the ear. The page raises the level one step per beep.
int tonegen_beeps(void);

// The beeps are not evenly spaced: the gap after each one is random (a quarter
// to two-thirds of a second), so a listener cannot tap on a rhythm. And every
// eight to ten beeps one slot is silent -- a "catch" -- so a tap in a silent
// slot shows the listener is guessing. Each slot is logged with the moment it
// reaches the output.
typedef struct {
	unsigned onset_ms; // on tonegen_now_ms()'s clock, when the slot is heard
	int level;		   // tenths of a dB below full scale
	bool catch_slot;   // a silent slot: nothing was played
	int beep_no;	   // tonegen_beeps() as this slot began
} tone_slot_t;

// A millisecond clock shared with the logged slots, for timing a tap.
unsigned tonegen_now_ms(void);

// The slot a tap at `tap_ms` answers: the latest one that began at least
// `min_delay_ms` and at most `max_delay_ms` before the tap. False when none
// fits (a tap too soon after the last beep, or long after it).
bool tonegen_slot_for_tap(unsigned tap_ms, int min_delay_ms, int max_delay_ms, tone_slot_t *out);

#endif /* TONEGEN_H */
