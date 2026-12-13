#include "soundtune.h"

#include <stdlib.h>
#include <string.h>

// The hearing check's pitches. Six octave-spaced tones is what quick screening
// audiometry uses; the two ends of the equaliser (31-125 Hz and 16 kHz) are not
// tested, because thresholds there say more about the headphones' seal and the
// room's hum than about the ear.
const int tune_test_freq[TUNE_TEST_FREQS] = {250, 500, 1000, 2000, 4000, 8000};

// The graphic equaliser band each test pitch lands on. The bands are 31, 62,
// 125, 250, 500, 1k, 2k, 4k, 8k and 16k Hz (eq.h), so 250 Hz is band 3.
static const int TEST_BAND[TUNE_TEST_FREQS] = {3, 4, 5, 6, 7, 8};

// How quiet a tone a typical young listener can just hear at each test pitch,
// in tenths of a dB SPL: the ISO 226:2003 threshold of hearing. The ear is far
// less sensitive at 250 Hz and 8 kHz than around 3 kHz; without this, everybody
// would come out of the check "needing" a bass and treble boost.
static const int ISO226_TENTHS[TUNE_TEST_FREQS] = {114, 44, 24, -13, -54, 126};

// The most the hearing correction may lift each test pitch, in tenths of a dB.
// Lowest at 250 Hz, where a poor result is usually a loose fit or background
// noise rather than the ear; highest at the top, where hearing really does fall
// away with age and loud music.
static const int HEARING_CAP_TENTHS[TUNE_TEST_FREQS] = {40, 60, 80, 80, 90, 90};

// Below this a left/right difference is treated as test noise, not as one ear
// hearing less: tapping a moment late is worth a couple of decibels.
#define BALANCE_MIN_DIFF_TENTHS 30
#define BALANCE_MAX_TENTHS 60 // never more than 6 dB of balance correction

// What one step of each listening choice does to the ten equaliser bands, in
// tenths of a dB. Bass is a low shelf of about 3 dB, treble a high shelf of
// about 2.5 dB, vocals a gentle 2 dB lift around 2 kHz where voices carry.
static const int TASTE_BASS[10] = {30, 30, 25, 10, 0, 0, 0, 0, 0, 0};
static const int TASTE_TREBLE[10] = {0, 0, 0, 0, 0, 0, 0, 10, 25, 25};
static const int TASTE_VOCALS[10] = {0, 0, 0, 0, 0, 10, 20, 15, 0, 0};

// The steps of the effects, from "no change" upwards.
static const int WARMTH_LEVEL[3] = {0, 64, 128};	   // Harmonic Controller levels (64 = the Mod's tuning)
static const int CROSSFEED_LEVEL[3] = {0, 45, 75};	   // crossfeed percent; 0 = off
static const int SOUNDFIELD_WIDTH[3] = {100, 125, 150}; // stereo width, hundredths

// How far each choice may go: {lowest step, highest step}.
static const int TASTE_RANGE[TUNE_TASTES][2] = {
	[TUNE_TASTE_BASS] = {-1, 2},
	[TUNE_TASTE_TREBLE] = {-1, 2},
	[TUNE_TASTE_VOCALS] = {-1, 1},
	[TUNE_TASTE_WARMTH] = {0, 2},
	[TUNE_TASTE_SPACE] = {0, 2},
};

#define GEQ_MAX_TENTHS 120 // the equaliser's +/-12 dB
#define GEQ_STEP_TENTHS 5  // and its half-dB steps

void tune_taste_range(tune_taste_t taste, int *min_step, int *max_step) {
	if (taste < 0 || taste >= TUNE_TASTES) {
		*min_step = *max_step = 0;
		return;
	}
	*min_step = TASTE_RANGE[taste][0];
	*max_step = TASTE_RANGE[taste][1];
}

bool tune_hearing_applies(tune_type_t type) { return type == TUNE_TYPE_EARBUDS || type == TUNE_TYPE_HEADPHONES; }

bool tune_taste_applies(tune_taste_t taste, tune_type_t type) {
	(void)type; // every choice makes sense everywhere; SPACE just means a different effect
	return taste >= 0 && taste < TUNE_TASTES;
}

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// Rounds to the nearest multiple of `step`, halves away from zero.
static int snap(int v, int step) {
	int half = step / 2;
	return v >= 0 ? (v + half) / step * step : -((-v + half) / step * step);
}

static int cmp_int(const void *a, const void *b) {
	int x = *(const int *)a, y = *(const int *)b;
	return (x > y) - (x < y);
}

void tune_hearing_curve(const tune_hearing_t *h, int out[10]) {
	memset(out, 0, 10 * sizeof(int));
	if (!h || !h->done) {
		return;
	}

	// Per pitch: how much louder than a typical ear this listener needed it,
	// averaged over the ears that answered.
	int dev[TUNE_TEST_FREQS];
	bool have[TUNE_TEST_FREQS];
	int sorted[TUNE_TEST_FREQS];
	int n = 0;
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		int sum = 0, ears = 0;
		for (int e = 0; e < TUNE_EARS; e++) {
			if (h->valid[e][f]) {
				sum += h->threshold_tenths[e][f];
				ears++;
			}
		}
		have[f] = ears > 0;
		if (have[f]) {
			dev[f] = sum / ears - ISO226_TENTHS[f];
			sorted[n++] = dev[f];
		}
	}
	// Three pitches is the least that says anything about a shape.
	if (n < 3) {
		return;
	}

	// The middle value is this listener's "normal". The headphones' real
	// loudness and the volume they were set to shift every pitch alike, so they
	// cancel out here; what is left is the shape of this ear through this device.
	qsort(sorted, (size_t)n, sizeof(int), cmp_int);
	int median = n % 2 ? sorted[n / 2] : (sorted[n / 2 - 1] + sorted[n / 2]) / 2;

	int comp[TUNE_TEST_FREQS] = {0};
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		if (!have[f]) {
			continue;
		}
		// Half the shortfall (the half-gain rule), only ever a lift, capped.
		comp[f] = clamp((dev[f] - median) / 2, 0, HEARING_CAP_TENTHS[f]);
		out[TEST_BAND[f]] = comp[f];
	}
	// The untested ends follow their nearest tested pitch, fading out: a
	// quarter and a half of 250 Hz's lift at 62 and 125 Hz, nothing at 31 Hz,
	// and three quarters of 8 kHz's at 16 kHz.
	out[1] = comp[0] / 4;
	out[2] = comp[0] / 2;
	out[9] = comp[TUNE_TEST_FREQS - 1] * 3 / 4;
}

// The left/right difference: positive when the left ear needed the tones
// louder. Over the pitches both ears answered.
static int ear_difference(const tune_hearing_t *h, bool *ok) {
	int sum = 0, n = 0;
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		if (h->valid[TUNE_EAR_LEFT][f] && h->valid[TUNE_EAR_RIGHT][f]) {
			sum += h->threshold_tenths[TUNE_EAR_LEFT][f] - h->threshold_tenths[TUNE_EAR_RIGHT][f];
			n++;
		}
	}
	*ok = n >= 3;
	return n ? sum / n : 0;
}

void tune_build(const tune_hearing_t *hearing, const int tastes[TUNE_TASTES], tune_type_t type, int strength,
				tune_result_t *out) {
	memset(out, 0, sizeof(*out));
	out->soundfield_width = 100;
	strength = clamp(strength, 0, 100);

	int steps[TUNE_TASTES];
	for (int t = 0; t < TUNE_TASTES; t++) {
		int lo, hi;
		tune_taste_range((tune_taste_t)t, &lo, &hi);
		steps[t] = tastes ? clamp(tastes[t], lo, hi) : 0;
	}

	bool use_hearing = hearing && hearing->done && tune_hearing_applies(type);
	int hearing_curve[10];
	tune_hearing_curve(use_hearing ? hearing : NULL, hearing_curve);

	// The equaliser: hearing correction at the chosen strength, plus the
	// listener's own taste on top.
	for (int b = 0; b < 10; b++) {
		int v = hearing_curve[b] * strength / 100;
		v += TASTE_BASS[b] * steps[TUNE_TASTE_BASS];
		v += TASTE_TREBLE[b] * steps[TUNE_TASTE_TREBLE];
		v += TASTE_VOCALS[b] * steps[TUNE_TASTE_VOCALS];
		out->geq_tenths[b] = clamp(snap(v, GEQ_STEP_TENTHS), -GEQ_MAX_TENTHS, GEQ_MAX_TENTHS);
	}

	// Balance: lean towards the ear that hears less, by half the difference.
	// The balance control only ever turns the other side down (eq.h), so this
	// is never a boost that could clip.
	if (use_hearing) {
		bool ok;
		int diff = ear_difference(hearing, &ok);
		if (ok && abs(diff) >= BALANCE_MIN_DIFF_TENTHS) {
			int bal = -diff / 2 * strength / 100; // left hears less -> lean left (negative)
			out->balance_tenths = clamp(snap(bal, 5), -BALANCE_MAX_TENTHS, BALANCE_MAX_TENTHS);
		}
	}

	out->harmonic_level = WARMTH_LEVEL[steps[TUNE_TASTE_WARMTH]];

	// "Space" is crossfeed on anything worn on the head, where hard-panned
	// recordings sit inside the skull; on speakers the sound already crosses
	// the room, so it widens the stereo image instead.
	if (type == TUNE_TYPE_SPEAKERS) {
		out->soundfield_width = SOUNDFIELD_WIDTH[steps[TUNE_TASTE_SPACE]];
	} else {
		out->crossfeed_level = CROSSFEED_LEVEL[steps[TUNE_TASTE_SPACE]];
	}
}

// ---------------------------------------------------------------------------
// the A/B ladder
// ---------------------------------------------------------------------------

void tune_ladder_start(tune_ladder_t *l, tune_taste_t taste) {
	memset(l, 0, sizeof(*l));
	l->taste = taste;
	int lo, hi;
	tune_taste_range(taste, &lo, &hi);
	if (hi >= 1) {
		l->step_a = 0;
		l->step_b = 1;
	} else if (lo <= -1) {
		l->step_a = 0;
		l->step_b = -1;
	} else {
		l->finished = true; // nothing to ask
	}
}

void tune_ladder_answer(tune_ladder_t *l, int choice) {
	if (l->finished) {
		return;
	}
	// "Can't tell" keeps step_a, which is always the smaller change of the two.
	int kept = choice == 1 ? l->step_b : l->step_a;
	l->result = kept;

	if (l->round > 0) {
		l->finished = true;
		return;
	}

	int lo, hi;
	tune_taste_range(l->taste, &lo, &hi);
	l->round = 1;
	if (kept > 0 && kept + 1 <= hi) {
		l->step_a = kept; // liked one step up: try two
		l->step_b = kept + 1;
	} else if (kept == 0 && l->step_b > 0 && lo <= -1) {
		l->step_a = 0; // preferred no change: try one step down
		l->step_b = -1;
	} else {
		l->finished = true;
	}
}
