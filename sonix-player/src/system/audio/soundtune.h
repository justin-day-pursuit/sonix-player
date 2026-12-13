#ifndef SOUNDTUNE_H
#define SOUNDTUNE_H

#include <stdbool.h>

// ---------------------------------------------------------------------------
// The arithmetic behind the guided sound setup
// ---------------------------------------------------------------------------
//
// The setup (gui/audio/profilewizard.c) asks two kinds of question:
//
//   1. An optional hearing check. A soft beep gets slowly louder, one ear at a
//      time, and the listener taps the moment they hear it. That gives, for
//      each ear and each test pitch, the quietest level they hear through THIS
//      pair of headphones at THIS volume -- a picture of ear and headphone
//      together, not a clinical audiogram, and never shown as one.
//   2. Listening choices. Their own music plays while they flip between two
//      versions ("Option 1" and "Option 2") and keep the one they like.
//
// This file turns those answers into settings the player already has: the
// 10-band graphic equaliser, a suggested channel balance, and crossfeed or
// soundfield. It has no interface and touches no hardware, so it is tested on
// a computer (tools/test-soundtune.c).
//
// Every number is a named constant or a small table at the top of soundtune.c,
// with the research it comes from (docs/sound-tuning-research.md): what is
// backed by a study and what is a judgement call is said there.

// The pitches the hearing check plays, in hertz, lowest first.
#define TUNE_TEST_FREQS 6
extern const int tune_test_freq[TUNE_TEST_FREQS];

// Left and right ear.
enum { TUNE_EAR_LEFT = 0, TUNE_EAR_RIGHT = 1, TUNE_EARS = 2 };

// What the hearing check found. Levels are in tenths of a dB below digital full
// scale (-720 means a tone at -72 dBFS was the quietest heard). A pitch the
// listener skipped, never heard, or answered too inconsistently to trust, is
// marked not valid, and no correction is made at it.
typedef struct {
	bool done; // the check was run at all
	bool valid[TUNE_EARS][TUNE_TEST_FREQS];
	int threshold_tenths[TUNE_EARS][TUNE_TEST_FREQS];
} tune_hearing_t;

// The listening choices, in the order they are asked, each a whole number of
// steps away from "no change". What one step means is in soundtune.c.
typedef enum {
	TUNE_TASTE_BASS = 0,
	TUNE_TASTE_TREBLE,
	TUNE_TASTE_WARMTH, // a gentle tilt: fuller low-mids, slightly softer top
	TUNE_TASTE_SPACE,  // crossfeed on headphones, stereo width on speakers
	TUNE_TASTE_VOCALS, // last, and skippable: the weakest evidence of the five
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

// The lowest and highest step a choice can end on, for this kind of device.
void tune_taste_range(tune_taste_t taste, tune_type_t type, int *min_step, int *max_step);

// What one step of an EQ-shaped choice does at its strongest band, in tenths of
// a dB (30 for 3 dB). For the review page's words. 0 for warmth and space.
int tune_taste_step_tenths(tune_taste_t taste);

// Whether the hearing check makes sense: headphones and earbuds only.
bool tune_hearing_applies(tune_type_t type);

// The hearing correction's strength, percent: 0 to 150, 100 being the rule as
// written in soundtune.c.
#define TUNE_STRENGTH_MAX 150

// Everything the setup decides, in the units of the player's own settings.
typedef struct {
	int geq_tenths[10];	   // graphic equaliser, tenths of a dB per band, snapped to 0.5 dB
	int balance_tenths;	   // a SUGGESTED balance (negative leans left); applied only if the listener agrees
	int crossfeed_level;   // 0 = off, else percent
	int crossfeed_cutoff;  // hertz, when on
	int soundfield_width;  // hundredths; 100 = untouched
} tune_result_t;

// Builds the result.
//
//   hearing   may be NULL or not done: then there is no hearing correction.
//   tastes    one step count per tune_taste_t.
//   strength  how much of the hearing correction to apply, 0..150 percent.
void tune_build(const tune_hearing_t *hearing, const int tastes[TUNE_TASTES], tune_type_t type, int strength,
				tune_result_t *out);

// The hearing correction alone, per graphic-EQ band, in tenths of a dB at the
// given strength. Zeros when there is no check or nothing worth correcting.
void tune_hearing_curve(const tune_hearing_t *hearing, int strength, int out_tenths[10]);

// An estimate of how much louder (positive) or quieter a result plays than
// flat, in tenths of a dB, from its EQ curve and crossfeed. Used to match the
// two options of an A/B pair: the louder one is turned down by the difference.
// A weighted power sum over the bands, weighted by a typical music spectrum and
// the ear's sensitivity -- an approximation, not a measurement of the track.
int tune_loudness_tenths(const tune_result_t *r);

// The highest band gain in a result, in tenths of a dB (0 if nothing is
// boosted): what the clip guard has to cover.
int tune_peak_tenths(const tune_result_t *r);

// ---------------------------------------------------------------------------
// The A/B ladder
//
// Each choice starts with "no change" against one step. Whenever the bigger
// change wins, the next question puts it against one step further, up to the
// end of the range; when "no change" wins, one step the other way is tried.
// A first "can't tell" is asked again with twice the step, since a difference
// nobody can hear says nothing about taste. Once a winner is found, the last
// question is asked once more with the options swapped: a listener who picks
// the other side the second time gets the smaller change of the two.
// "Can't tell" always keeps the smaller change.
// ---------------------------------------------------------------------------

typedef struct {
	tune_taste_t taste;
	int lo, hi;		  // the range for this device
	int step_a;		  // the two steps being compared now; step_a is always
	int step_b;		  //   the smaller change of the two
	int result;		  // the step chosen
	int questions;	  // asked so far
	bool doubled;	  // a first "can't tell" has been retried at twice the step
	bool tried_down;  // "no change" has already been put against a step down
	bool confirming;  // this question repeats the last, with the sides swapped
	bool inconsistent;// the repeat disagreed with the first answer
	bool finished;
} tune_ladder_t;

void tune_ladder_start(tune_ladder_t *l, tune_taste_t taste, tune_type_t type);

// `choice`: 0 keeps step_a, 1 keeps step_b, -1 is "can't tell".
void tune_ladder_answer(tune_ladder_t *l, int choice);

#endif /* SOUNDTUNE_H */
