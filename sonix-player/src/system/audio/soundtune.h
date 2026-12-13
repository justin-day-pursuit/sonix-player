#ifndef SOUNDTUNE_H
#define SOUNDTUNE_H

#include <stdbool.h>

// ---------------------------------------------------------------------------
// The arithmetic behind the guided sound setup
// ---------------------------------------------------------------------------
//
// The setup (gui/audio/profilewizard.c) asks two kinds of question:
//
//   1. A hearing check. A soft beeping tone gets slowly louder, one ear at a
//      time, and the listener taps the moment they hear it. That gives, for each
//      ear and each test pitch, the quietest level they can hear through THIS
//      pair of headphones at THIS volume.
//   2. Listening choices. Their own music plays while they flip between two
//      versions ("Option 1" and "Option 2") and keep the one they like: a little
//      more bass or not, brighter or not, and so on.
//
// This file turns those answers into settings the player already has: the
// 10-band graphic equaliser, channel balance, the Harmonic Controller, and
// crossfeed or soundfield. It has no interface and touches no hardware, so it
// can be tested on a computer (tools/test-soundtune.c).
//
// For someone maintaining it: every number that shapes the result is a named
// constant or a small table near the top of soundtune.c, with a note on why it
// is that number. Changing how strong the hearing correction is, or how much
// "more bass" means, is a one-line edit there.

// The pitches the hearing check plays, in hertz, lowest first.
#define TUNE_TEST_FREQS 6
extern const int tune_test_freq[TUNE_TEST_FREQS];

// Left and right ear.
enum { TUNE_EAR_LEFT = 0, TUNE_EAR_RIGHT = 1, TUNE_EARS = 2 };

// What the hearing check found. Levels are in tenths of a dB below digital full
// scale (so -720 means a tone at -72 dBFS was the quietest heard). A pitch the
// listener skipped, or that never got an answer, is marked not valid.
typedef struct {
	bool done; // the check was run at all
	bool valid[TUNE_EARS][TUNE_TEST_FREQS];
	int threshold_tenths[TUNE_EARS][TUNE_TEST_FREQS];
} tune_hearing_t;

// The listening choices, each a whole number of steps away from "no change".
// What one step means is in soundtune.c (TASTE_* tables).
typedef enum {
	TUNE_TASTE_BASS = 0,
	TUNE_TASTE_TREBLE,
	TUNE_TASTE_VOCALS,
	TUNE_TASTE_WARMTH, // the Harmonic Controller
	TUNE_TASTE_SPACE,  // crossfeed on headphones, stereo width on speakers
	TUNE_TASTES
} tune_taste_t;

// How the music reaches the listener. It decides which questions make sense:
// a hearing check through a speaker across the room measures the room, and
// crossfeed is a headphone-only idea.
typedef enum {
	TUNE_TYPE_EARBUDS = 0, // in-ear monitors and earbuds
	TUNE_TYPE_HEADPHONES,  // on-ear and over-ear
	TUNE_TYPE_SPEAKERS,	   // a Bluetooth speaker, or an amplifier on line out
	TUNE_TYPES
} tune_type_t;

// The lowest and highest step a choice can end on.
void tune_taste_range(tune_taste_t taste, int *min_step, int *max_step);

// Whether the setup asks about this choice for this kind of listening.
bool tune_taste_applies(tune_taste_t taste, tune_type_t type);

// Whether the hearing check makes sense: headphones and earbuds only.
bool tune_hearing_applies(tune_type_t type);

// Everything the setup decides, in the units of the player's own settings.
typedef struct {
	int geq_tenths[10];	  // graphic equaliser, tenths of a dB per band, snapped to 0.5 dB
	int balance_tenths;	  // channel balance, tenths of a dB (negative leans left)
	int harmonic_level;	  // 0 = off, else the Harmonic Controller's level
	int crossfeed_level;  // 0 = off, else percent
	int soundfield_width; // hundredths; 100 = untouched
} tune_result_t;

// Builds the result.
//
//   hearing   may be NULL or not done: then there is no hearing correction.
//   tastes    one step count per tune_taste_t.
//   strength  how much of the hearing correction to apply, 0..100 percent.
//
// The hearing correction is relative: it never knows how loud the headphones
// really are, only which pitches this listener needed louder than the others,
// compared with what a typical young ear needs (the ISO 226 threshold curve).
// Those pitches are lifted by half the difference (the "half-gain rule" hearing
// aid fitters start from), capped, and never cut.
void tune_build(const tune_hearing_t *hearing, const int tastes[TUNE_TASTES], tune_type_t type, int strength,
				tune_result_t *out);

// The hearing correction alone, per graphic-EQ band, in tenths of a dB at full
// strength. For the review page's picture. Zeros when there is no check.
void tune_hearing_curve(const tune_hearing_t *hearing, int out_tenths[10]);

// ---------------------------------------------------------------------------
// The A/B ladder
//
// Each choice is asked at most twice. First "no change" against one step up.
// If the step up wins, it is then put against two steps; if "no change" wins and
// the choice can go down, it is put against one step down. "Can't tell" keeps
// whichever of the two is the smaller change. That finds one of up to four
// settings in two questions, which keeps the whole setup a few minutes long.
// ---------------------------------------------------------------------------

typedef struct {
	tune_taste_t taste;
	int round;		// 0 or 1
	int step_a;		// the two steps being compared this round
	int step_b;
	int result;		// the step chosen so far
	bool finished;
} tune_ladder_t;

void tune_ladder_start(tune_ladder_t *l, tune_taste_t taste);

// `choice`: 0 keeps step_a, 1 keeps step_b, -1 is "can't tell".
void tune_ladder_answer(tune_ladder_t *l, int choice);

#endif /* SOUNDTUNE_H */
