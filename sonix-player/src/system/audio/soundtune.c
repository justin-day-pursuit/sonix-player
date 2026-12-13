#include "soundtune.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// ===========================================================================
// The numbers, and where they come from
//
// Sources are in docs/sound-tuning-research.md at the top of the repository.
// [E] marks a number backed by a study, [J] a
// judgement call made from the direction of the evidence, to be checked by ear.
// ===========================================================================

// The hearing check's pitches. Octave-spaced screening frequencies. 250 Hz and
// 8 kHz are the least reliable through consumer headphones (fit, seal and room
// noise move them by 10 dB or more), which is why they get wider dead-bands and
// smaller caps below. [E: Guo 2021, ANSI S3.1 ambient limits]
const int tune_test_freq[TUNE_TEST_FREQS] = {250, 500, 1000, 2000, 4000, 8000};

// The graphic equaliser band each test pitch lands on. The bands are 31, 62,
// 125, 250, 500, 1k, 2k, 4k, 8k and 16k Hz (eq.h), so 250 Hz is band 3.
static const int TEST_BAND[TUNE_TEST_FREQS] = {3, 4, 5, 6, 7, 8};

// How quiet a tone a typical young listener just hears at each test pitch, in
// tenths of a dB SPL: the free-field threshold curve (ISO 389-7 / ISO 226).
// Subtracted so the ear's natural insensitivity at the ends is not mistaken
// for a loss. The free-field shape suits headphones tuned to sound natural
// better than the clinical earphone tables. [E: values checked against a
// published reproduction to within 1 dB; 500 Hz unverified]
static const int ISO226_TENTHS[TUNE_TEST_FREQS] = {114, 44, 24, -13, -54, 126};

// The listener's "normal" is the middle of their own 500 Hz, 1 kHz and 2 kHz
// answers: the steadiest pitches, so the shaky ends cannot move the anchor.
// Measuring against the listener's own level cancels the volume knob and the
// headphones' overall loudness. [J, from the accuracy research]
static const bool ANCHOR_PITCH[TUNE_TEST_FREQS] = {false, true, true, true, false, false};

// Differences smaller than this are treated as measurement noise and get no
// correction at all. Even a calibrated home test lands within 5 dB of a clinic
// only about half the time per pitch, so smaller "losses" are mostly noise.
// [E: Mahomed 2013 SD 6 dB; Guo 2021 53 % within 5 dB. Exact values J]
static const int DEAD_BAND_TENTHS[TUNE_TEST_FREQS] = {150, 100, 100, 100, 100, 150};

// The share of the remaining shortfall that becomes boost: about a third.
// Hearing-aid rules prescribe 0.31 x the loss (NAL-R) and below; music
// listeners and self-fitters settle below prescription, and loud music needs
// even less. Half-gain over-prescribes. [E: Byrne & Dillon 1986, Keidser
// 2011, Vaisberg 2021, Perry 2019; 0.3 itself J]
#define GAIN_FRACTION_PERCENT 30

// The most the hearing correction may lift each test pitch, tenths of a dB.
// Small at the unreliable ends; music listeners want no extra bass boost from
// a fitting and less treble than speech rules give. [J]
static const int HEARING_CAP_TENTHS[TUNE_TEST_FREQS] = {30, 40, 60, 60, 60, 60};

// A correction smaller than 1.5 dB is not worth a filter. [J]
#define HEARING_MIN_TENTHS 15

// Balance: only suggested when the ears differ by at least 10 dB, the same way
// round at most of the mid pitches, and then only 17 % of the difference, at
// most 3 dB: centring an image takes far less than the threshold difference.
// The listener confirms it. [E, weak: a 3-subject pilot found ~15 %; exact
// values J]
#define BALANCE_TRIGGER_TENTHS 100
#define BALANCE_PERCENT 17
#define BALANCE_MAX_TENTHS 30

// What one step of each EQ-shaped choice does to the ten bands, tenths of a dB.
//   Bass: a ~3 dB low shelf, tapering off at 125/250 Hz -- in the headphone
//     research a shelf reaching above ~105 Hz started to muddy voices.
//     [E: Harman (Olive) 105 Hz shelf; 3 dB step E: JND ~3 dB at 100 Hz]
//   Treble: a 3 dB shelf from ~5 kHz up, clear of the vocals band. 2.5 dB was
//     at the edge of what people reliably hear. [E: Kin & Dobrucki 2016]
//   Vocals: a 3 dB lift centred near 3 kHz, about an octave wide. [J]
//   Warmth: a gentle tilt, +1.5 dB around 200 Hz and -1 dB at the top per
//     step: "warm" follows tonal balance more than distortion. [E, moderate:
//     spectral-centroid studies; amounts J]
static const int TASTE_BASS[10] = {30, 30, 20, 5, 0, 0, 0, 0, 0, 0};
static const int TASTE_TREBLE[10] = {0, 0, 0, 0, 0, 0, 0, 10, 30, 30};
static const int TASTE_VOCALS[10] = {0, 0, 0, 0, 0, 5, 25, 20, 0, 0};
static const int TASTE_WARMTH[10] = {0, 0, 10, 15, 5, 0, 0, 0, -10, -10};

// Space on headphones: off, then the two classic crossfeed tunings -- about
// -9.5 dB at 650 Hz (Meier, gentlest) and -6 dB at 700 Hz (Moy). The old 75 %
// step was stronger than any established design. The level is the player's
// crossfeed percentage: 35 % is -9.1 dB, 50 % is -6 dB. [E: bs2b presets]
static const int CROSSFEED_LEVEL[3] = {0, 35, 50};
static const int CROSSFEED_CUTOFF[3] = {0, 650, 700};
// Space on speakers: untouched, or a modest widening; 1.5 added too much
// out-of-phase energy for the evidence behind it. [E, weak: Lorho 2006]
static const int SOUNDFIELD_WIDTH[2] = {100, 120};

// How far each choice may go: {lowest step, highest step}. Bass reaches
// further up than down: about one listener in six wants 4-6 dB more bass than
// a good target, one in five about 2 dB less. Treble the other way: older
// listeners lean brighter, younger ones prefer less. [E: Olive 2019, 2024]
static const int TASTE_RANGE[TUNE_TASTES][2] = {
	[TUNE_TASTE_BASS] = {-1, 3},
	[TUNE_TASTE_TREBLE] = {-2, 1},
	[TUNE_TASTE_WARMTH] = {0, 2},
	[TUNE_TASTE_SPACE] = {0, 2},
	[TUNE_TASTE_VOCALS] = {-1, 1},
};

// Hearing correction and taste together may lift a band at most this far. [J]
#define COMBINED_MAX_TENTHS 90
#define GEQ_MAX_TENTHS 120 // the equaliser's own +/-12 dB
#define GEQ_STEP_TENTHS 5  // and its half-dB steps

// For the loudness estimate: how much each band contributes to how loud music
// sounds -- a typical music spectrum times the ear's sensitivity, per octave
// band, summing to 1000. [J: shaped after K-weighting and long-term music
// spectra; good enough to match two options within about a decibel]
static const int LOUDNESS_WEIGHT[10] = {20, 50, 90, 120, 130, 140, 150, 130, 100, 70};

// ===========================================================================

void tune_taste_range(tune_taste_t taste, tune_type_t type, int *min_step, int *max_step) {
	if (taste < 0 || taste >= TUNE_TASTES) {
		*min_step = *max_step = 0;
		return;
	}
	*min_step = TASTE_RANGE[taste][0];
	*max_step = TASTE_RANGE[taste][1];
	if (taste == TUNE_TASTE_SPACE && type == TUNE_TYPE_SPEAKERS) {
		*max_step = 1; // only one widening step on speakers
	}
}

int tune_taste_step_tenths(tune_taste_t taste) {
	switch (taste) {
	case TUNE_TASTE_BASS:
		return TASTE_BASS[0];
	case TUNE_TASTE_TREBLE:
		return TASTE_TREBLE[9];
	case TUNE_TASTE_VOCALS:
		return TASTE_VOCALS[6];
	default:
		return 0;
	}
}

bool tune_hearing_applies(tune_type_t type) { return type == TUNE_TYPE_EARBUDS || type == TUNE_TYPE_HEADPHONES; }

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

static int median(int *v, int n) {
	qsort(v, (size_t)n, sizeof(int), cmp_int);
	return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

void tune_hearing_curve(const tune_hearing_t *h, int strength, int out[10]) {
	memset(out, 0, 10 * sizeof(int));
	if (!h || !h->done) {
		return;
	}
	strength = clamp(strength, 0, TUNE_STRENGTH_MAX);

	// Per pitch: how much louder than a typical ear this listener needed it,
	// averaged over the ears that answered.
	int dev[TUNE_TEST_FREQS];
	bool have[TUNE_TEST_FREQS];
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		int sum = 0, ears = 0;
		for (int e = 0; e < TUNE_EARS; e++) {
			if (h->valid[e][f]) {
				sum += h->threshold_tenths[e][f];
				ears++;
			}
		}
		have[f] = ears > 0;
		dev[f] = have[f] ? sum / ears - ISO226_TENTHS[f] : 0;
	}

	// 250 Hz reading far worse than 500 Hz is almost always background noise
	// or a loose fit, not the ear: it is left out rather than boosted.
	if (have[0] && have[1] && dev[0] > dev[1] + 100) {
		have[0] = false;
	}

	// The anchor: the middle of the steady mid pitches, or of everything
	// answered if fewer than two of those are.
	int pool[TUNE_TEST_FREQS], n = 0;
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		if (have[f] && ANCHOR_PITCH[f]) {
			pool[n++] = dev[f];
		}
	}
	if (n < 2) {
		n = 0;
		for (int f = 0; f < TUNE_TEST_FREQS; f++) {
			if (have[f]) {
				pool[n++] = dev[f];
			}
		}
		if (n < 3) {
			return; // too little to say anything about a shape
		}
	}
	int anchor = median(pool, n);

	int gain[TUNE_TEST_FREQS] = {0};
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		if (!have[f]) {
			continue;
		}
		int excess = dev[f] - anchor - DEAD_BAND_TENTHS[f];
		if (excess <= 0) {
			continue;
		}
		int g = excess * GAIN_FRACTION_PERCENT / 100 * strength / 100;
		g = clamp(g, 0, HEARING_CAP_TENTHS[f]);
		gain[f] = g < HEARING_MIN_TENTHS ? 0 : g;
		out[TEST_BAND[f]] = gain[f];
	}
	// The untested ends: nothing at 31 and 62 Hz; 125 Hz half of 250 Hz's
	// lift; 16 kHz half of 8 kHz's, at most 3 dB.
	out[2] = gain[0] / 2;
	out[9] = clamp(gain[TUNE_TEST_FREQS - 1] / 2, 0, 30);
	for (int b = 0; b < 10; b++) {
		out[b] = snap(out[b], GEQ_STEP_TENTHS);
	}
}

// The suggested balance, or 0 when the ears do not clearly differ.
static int balance_suggestion(const tune_hearing_t *h, int strength) {
	int sum = 0, n = 0, left_worse = 0, right_worse = 0;
	for (int f = 1; f <= 4; f++) { // 500 Hz to 4 kHz: the pitches worth trusting
		if (h->valid[TUNE_EAR_LEFT][f] && h->valid[TUNE_EAR_RIGHT][f]) {
			int d = h->threshold_tenths[TUNE_EAR_LEFT][f] - h->threshold_tenths[TUNE_EAR_RIGHT][f];
			sum += d;
			n++;
			left_worse += d > 0;
			right_worse += d < 0;
		}
	}
	if (n < 3) {
		return 0;
	}
	int diff = sum / n; // positive: the left ear needed the tones louder
	bool consistent = (diff > 0 ? left_worse : right_worse) >= n - 1;
	if (!consistent || abs(diff) < BALANCE_TRIGGER_TENTHS) {
		return 0;
	}
	// Lean towards the ear that hears less: negative leans left (eq.h).
	int bal = -diff * BALANCE_PERCENT / 100 * strength / 100;
	return clamp(snap(bal, 5), -BALANCE_MAX_TENTHS, BALANCE_MAX_TENTHS);
}

void tune_build(const tune_hearing_t *hearing, const int tastes[TUNE_TASTES], tune_type_t type, int strength,
				tune_result_t *out) {
	memset(out, 0, sizeof(*out));
	out->soundfield_width = 100;
	strength = clamp(strength, 0, TUNE_STRENGTH_MAX);

	int steps[TUNE_TASTES];
	for (int t = 0; t < TUNE_TASTES; t++) {
		int lo, hi;
		tune_taste_range((tune_taste_t)t, type, &lo, &hi);
		steps[t] = tastes ? clamp(tastes[t], lo, hi) : 0;
	}

	bool use_hearing = hearing && hearing->done && tune_hearing_applies(type);
	int hearing_curve[10];
	tune_hearing_curve(use_hearing ? hearing : NULL, strength, hearing_curve);

	for (int b = 0; b < 10; b++) {
		int v = hearing_curve[b];
		v += TASTE_BASS[b] * steps[TUNE_TASTE_BASS];
		v += TASTE_TREBLE[b] * steps[TUNE_TASTE_TREBLE];
		v += TASTE_VOCALS[b] * steps[TUNE_TASTE_VOCALS];
		v += TASTE_WARMTH[b] * steps[TUNE_TASTE_WARMTH];
		out->geq_tenths[b] = clamp(snap(v, GEQ_STEP_TENTHS), -GEQ_MAX_TENTHS, COMBINED_MAX_TENTHS);
	}

	if (use_hearing) {
		out->balance_tenths = balance_suggestion(hearing, strength);
	}

	// "Space" is crossfeed on anything worn on the head, where hard-panned
	// recordings sit inside the skull; on speakers the sound already crosses
	// the room, so it widens the stereo image instead.
	if (type == TUNE_TYPE_SPEAKERS) {
		out->soundfield_width = SOUNDFIELD_WIDTH[steps[TUNE_TASTE_SPACE]];
	} else {
		out->crossfeed_level = CROSSFEED_LEVEL[steps[TUNE_TASTE_SPACE]];
		out->crossfeed_cutoff = CROSSFEED_CUTOFF[steps[TUNE_TASTE_SPACE]];
	}
}

int tune_peak_tenths(const tune_result_t *r) {
	int peak = 0;
	for (int b = 0; b < 10; b++) {
		if (r->geq_tenths[b] > peak) {
			peak = r->geq_tenths[b];
		}
	}
	return peak;
}

int tune_loudness_tenths(const tune_result_t *r) {
	// The player's crossfeed divides by (1 + level) so a centred signal keeps
	// its level where the two channels add up (below the cutoff); above it the
	// direct sound alone is left, quieter by that factor. Counted as a cut on
	// the bands above the cutoff, half of it on the band straddling it.
	double cf_db = r->crossfeed_level > 0 ? -20.0 * log10(1.0 + r->crossfeed_level / 100.0) : 0.0;
	double sum = 0.0;
	for (int b = 0; b < 10; b++) {
		double g = r->geq_tenths[b] / 10.0;
		if (r->crossfeed_level > 0) {
			g += b >= 5 ? cf_db : b == 4 ? cf_db / 2.0 : 0.0; // 1 kHz up; 500 Hz straddles
		}
		sum += LOUDNESS_WEIGHT[b] / 1000.0 * pow(10.0, g / 10.0);
	}
	return (int)lround(100.0 * log10(sum)); // tenths of a dB
}

// ===========================================================================
// the A/B ladder
// ===========================================================================

void tune_ladder_start(tune_ladder_t *l, tune_taste_t taste, tune_type_t type) {
	memset(l, 0, sizeof(*l));
	l->taste = taste;
	tune_taste_range(taste, type, &l->lo, &l->hi);
	l->step_a = 0;
	if (l->hi >= 1) {
		l->step_b = 1;
	} else if (l->lo <= -1) {
		l->step_b = -1;
		l->tried_down = true;
	} else {
		l->finished = true; // nothing to ask
	}
}

static bool in_range(const tune_ladder_t *l, int step) { return step >= l->lo && step <= l->hi; }

void tune_ladder_answer(tune_ladder_t *l, int choice) {
	if (l->finished) {
		return;
	}
	l->questions++;

	// The repeat, sides swapped: a different answer this time means the
	// preference is not firm, and the smaller change is the safe one.
	if (l->confirming) {
		int kept = choice == 1 ? l->step_b : l->step_a;
		if (kept != l->result) {
			l->inconsistent = true;
			l->result = l->step_a;
		}
		l->finished = true;
		return;
	}

	if (choice == -1) {
		// The very first question unheard: try again with twice the step.
		if (l->questions == 1 && !l->doubled && in_range(l, l->step_b * 2)) {
			l->step_b *= 2;
			l->doubled = true;
			return;
		}
		l->result = l->step_a; // can't tell keeps the smaller change
		l->finished = true;
		return;
	}

	if (choice == 1) {
		// The bigger change won: try one step further the same way.
		int dir = l->step_b > 0 ? 1 : -1;
		if (in_range(l, l->step_b + dir)) {
			l->step_a = l->step_b;
			l->step_b += dir;
			return;
		}
		l->result = l->step_b; // as far as the range goes
	} else {
		// The smaller change won. From "no change" against a step up, try a
		// step down before settling.
		if (l->step_a == 0 && l->step_b > 0 && !l->tried_down && in_range(l, -1)) {
			l->step_b = -1;
			l->tried_down = true;
			return;
		}
		l->result = l->step_a;
		// "No change" preferred both up and down is already a firm answer.
		if (l->result == 0 && l->tried_down) {
			l->finished = true;
			return;
		}
	}
	l->confirming = true; // ask the deciding question once more, sides swapped
}
