// Checks the guided sound setup's arithmetic (sonix-player/src/system/audio/soundtune.c)
// on a computer, no device needed. Run from the repository root:
//
//     cc -I sonix-player -o /tmp/test-soundtune tools/test-soundtune.c \
//        sonix-player/src/system/audio/soundtune.c -lm && /tmp/test-soundtune
//
// Prints each case and exits non-zero if any expectation fails.

#include <stdio.h>
#include <string.h>

#include "src/system/audio/soundtune.h"

static int failures;

#define EXPECT(cond, ...)                   \
	do {                                    \
		if (!(cond)) {                      \
			printf("  FAIL: " __VA_ARGS__); \
			printf("\n");                   \
			failures++;                     \
		}                                   \
	} while (0)

static void print_geq(const char *what, const int *g) {
	printf("  %-10s", what);
	for (int b = 0; b < 10; b++) {
		printf(" %+5.1f", g[b] / 10.0);
	}
	printf("\n");
}

static bool flat(const int *g) {
	for (int b = 0; b < 10; b++) {
		if (g[b]) {
			return false;
		}
	}
	return true;
}

// A listener whose thresholds follow the typical-ear curve exactly, offset by
// `offset` (headphone loudness and volume): should need no correction at all.
static void fill_normal(tune_hearing_t *h, int offset) {
	static const int iso[TUNE_TEST_FREQS] = {114, 44, 24, -13, -54, 126};
	memset(h, 0, sizeof(*h));
	h->done = true;
	for (int e = 0; e < TUNE_EARS; e++) {
		for (int f = 0; f < TUNE_TEST_FREQS; f++) {
			h->valid[e][f] = true;
			h->threshold_tenths[e][f] = iso[f] + offset;
		}
	}
}

// Walks a ladder with a scripted list of answers; returns the result.
static int ladder(tune_taste_t t, tune_type_t type, const int *answers, int n, int *questions, bool *inconsistent) {
	tune_ladder_t l;
	tune_ladder_start(&l, t, type);
	for (int i = 0; i < n && !l.finished; i++) {
		tune_ladder_answer(&l, answers[i]);
	}
	EXPECT(l.finished, "ladder for taste %d not finished after %d answers", t, n);
	if (questions) {
		*questions = l.questions;
	}
	if (inconsistent) {
		*inconsistent = l.inconsistent;
	}
	return l.result;
}

int main(void) {
	int zero[TUNE_TASTES] = {0};
	tune_result_t r;
	tune_hearing_t h;

	printf("1. typical hearing, no taste: flat, no balance\n");
	fill_normal(&h, -800);
	tune_build(&h, zero, TUNE_TYPE_HEADPHONES, 100, &r);
	print_geq("geq", r.geq_tenths);
	EXPECT(flat(r.geq_tenths), "not flat");
	EXPECT(r.balance_tenths == 0, "balance %d", r.balance_tenths);

	printf("2. measurement noise (+/-8 dB scatter) is ignored by the dead-band\n");
	fill_normal(&h, -800);
	int noise[TUNE_TEST_FREQS] = {80, -60, 40, -50, 70, 90};
	for (int e = 0; e < TUNE_EARS; e++) {
		for (int f = 0; f < TUNE_TEST_FREQS; f++) {
			h.threshold_tenths[e][f] += noise[f];
		}
	}
	tune_build(&h, zero, TUNE_TYPE_HEADPHONES, 150, &r);
	print_geq("geq", r.geq_tenths);
	EXPECT(flat(r.geq_tenths), "noise produced a boost");

	printf("3. 30 dB loss at 4k and 8k: 0.3 x (30 - dead-band), capped at 6 dB\n");
	fill_normal(&h, -800);
	for (int e = 0; e < TUNE_EARS; e++) {
		h.threshold_tenths[e][4] += 300;
		h.threshold_tenths[e][5] += 300;
	}
	tune_build(&h, zero, TUNE_TYPE_EARBUDS, 100, &r);
	print_geq("geq", r.geq_tenths);
	EXPECT(r.geq_tenths[7] == 60, "4k %d, want 6.0 (0.3 x 20 dB)", r.geq_tenths[7]);
	EXPECT(r.geq_tenths[8] == 45, "8k %d, want 4.5 (0.3 x 15 dB)", r.geq_tenths[8]);
	EXPECT(r.geq_tenths[9] == 20, "16k %d, want half of 8k snapped: 2.0", r.geq_tenths[9]);
	EXPECT(r.geq_tenths[5] == 0, "1k %d", r.geq_tenths[5]);

	printf("4. same loss at 50 %% and 150 %% strength\n");
	tune_build(&h, zero, TUNE_TYPE_EARBUDS, 50, &r);
	print_geq("50 %", r.geq_tenths);
	EXPECT(r.geq_tenths[7] == 30, "4k at 50 %% is %d, want 3.0", r.geq_tenths[7]);
	tune_build(&h, zero, TUNE_TYPE_EARBUDS, 150, &r);
	print_geq("150 %", r.geq_tenths);
	EXPECT(r.geq_tenths[7] == 60, "4k at 150 %% is %d, want capped 6.0", r.geq_tenths[7]);

	printf("5. 250 Hz far worse than 500 Hz is treated as room noise, not boosted\n");
	fill_normal(&h, -800);
	for (int e = 0; e < TUNE_EARS; e++) {
		h.threshold_tenths[e][0] += 250;
	}
	tune_build(&h, zero, TUNE_TYPE_HEADPHONES, 100, &r);
	EXPECT(r.geq_tenths[3] == 0 && r.geq_tenths[2] == 0, "250 Hz boosted to %d", r.geq_tenths[3]);

	printf("6. speakers ignore the hearing check\n");
	fill_normal(&h, -800);
	h.threshold_tenths[0][4] += 300;
	h.threshold_tenths[1][4] += 300;
	tune_build(&h, zero, TUNE_TYPE_SPEAKERS, 100, &r);
	EXPECT(flat(r.geq_tenths), "speaker curve not flat");

	printf("7. left ear 12 dB less sensitive throughout: suggested balance 17 %%, max 3 dB\n");
	fill_normal(&h, -800);
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		h.threshold_tenths[TUNE_EAR_LEFT][f] += 120;
	}
	tune_build(&h, zero, TUNE_TYPE_HEADPHONES, 100, &r);
	printf("  balance %+d tenths\n", r.balance_tenths);
	EXPECT(r.balance_tenths == -20, "balance %d, want -20 (17 %% of 12 dB, snapped)", r.balance_tenths);
	fill_normal(&h, -800);
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		h.threshold_tenths[TUNE_EAR_RIGHT][f] += 300;
	}
	tune_build(&h, zero, TUNE_TYPE_HEADPHONES, 100, &r);
	EXPECT(r.balance_tenths == 30, "30 dB right loss: balance %d, want capped +30", r.balance_tenths);

	printf("8. a 6 dB, or an inconsistent, ear difference gives no balance\n");
	fill_normal(&h, -800);
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		h.threshold_tenths[TUNE_EAR_LEFT][f] += 60;
	}
	tune_build(&h, zero, TUNE_TYPE_HEADPHONES, 100, &r);
	EXPECT(r.balance_tenths == 0, "6 dB difference: balance %d", r.balance_tenths);
	fill_normal(&h, -800);
	int mixed[TUNE_TEST_FREQS] = {0, 300, -150, 300, -150, 0}; // averages 7.5 dB... and flips sign
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		h.threshold_tenths[TUNE_EAR_LEFT][f] += mixed[f];
	}
	tune_build(&h, zero, TUNE_TYPE_HEADPHONES, 100, &r);
	EXPECT(r.balance_tenths == 0, "inconsistent difference: balance %d", r.balance_tenths);

	printf("9. tastes: bass +3, treble -2, warmth 2, space 2, vocals +1\n");
	int tastes[TUNE_TASTES] = {[TUNE_TASTE_BASS] = 3,
							   [TUNE_TASTE_TREBLE] = -2,
							   [TUNE_TASTE_WARMTH] = 2,
							   [TUNE_TASTE_SPACE] = 2,
							   [TUNE_TASTE_VOCALS] = 1};
	tune_build(NULL, tastes, TUNE_TYPE_HEADPHONES, 100, &r);
	print_geq("geq", r.geq_tenths);
	EXPECT(r.geq_tenths[0] == 90, "31 Hz %d, want +9.0", r.geq_tenths[0]);
	EXPECT(r.geq_tenths[9] == -80, "16k %d, want -6 treble -2 warmth = -8.0", r.geq_tenths[9]);
	EXPECT(r.crossfeed_level == 50 && r.crossfeed_cutoff == 700, "crossfeed %d @ %d", r.crossfeed_level,
		   r.crossfeed_cutoff);
	EXPECT(r.soundfield_width == 100, "soundfield %d", r.soundfield_width);
	tune_build(NULL, tastes, TUNE_TYPE_SPEAKERS, 100, &r);
	EXPECT(r.crossfeed_level == 0 && r.soundfield_width == 120, "speakers: crossfeed %d width %d",
		   r.crossfeed_level, r.soundfield_width);

	printf("10. hearing + taste never lift a band past +9 dB\n");
	fill_normal(&h, -800);
	h.threshold_tenths[0][1] += 400;
	h.threshold_tenths[1][1] += 400; // 500 Hz: +4 dB correction (cap)
	int warm[TUNE_TASTES] = {[TUNE_TASTE_BASS] = 3, [TUNE_TASTE_WARMTH] = 2};
	tune_build(&h, warm, TUNE_TYPE_HEADPHONES, 150, &r);
	print_geq("geq", r.geq_tenths);
	for (int b = 0; b < 10; b++) {
		EXPECT(r.geq_tenths[b] <= 90, "band %d is %d", b, r.geq_tenths[b]);
	}

	printf("11. loudness estimate: flat is 0; a boost is louder; crossfeed is quieter\n");
	memset(&r, 0, sizeof(r));
	r.soundfield_width = 100;
	int l0 = tune_loudness_tenths(&r);
	r.geq_tenths[0] = r.geq_tenths[1] = 60;
	int l_bass = tune_loudness_tenths(&r);
	memset(r.geq_tenths, 0, sizeof(r.geq_tenths));
	r.crossfeed_level = 50;
	int l_cf = tune_loudness_tenths(&r);
	printf("  flat %+d, bass +6 %+d, crossfeed 50 %% %+d (tenths of a dB)\n", l0, l_bass, l_cf);
	EXPECT(l0 == 0, "flat loudness %d", l0);
	EXPECT(l_bass > 0 && l_bass < 20, "bass +6 dB loudness %d, want small and positive", l_bass);
	EXPECT(l_cf < -10, "crossfeed loudness %d, want clearly negative", l_cf);

	printf("12. ladder\n");
	int q;
	bool inc;
	int a1[] = {1, 1, 1, 1}; // keeps choosing more bass, confirms
	EXPECT(ladder(TUNE_TASTE_BASS, TUNE_TYPE_HEADPHONES, a1, 4, &q, &inc) == 3 && !inc, "bass climb");
	int a2[] = {1, 0, 0}; // +1 over 0, then +1 over +2, confirmed
	EXPECT(ladder(TUNE_TASTE_BASS, TUNE_TYPE_HEADPHONES, a2, 3, NULL, &inc) == 1 && !inc, "bass +1");
	int a3[] = {1, 0, 1}; // +1, then +1 over +2, then the repeat picks +2: inconsistent -> smaller
	EXPECT(ladder(TUNE_TASTE_BASS, TUNE_TYPE_HEADPHONES, a3, 3, NULL, &inc) == 1 && inc, "inconsistent");
	int a4[] = {0, 1, 1, 1}; // no change, then -1 over 0, then -2 over -1 (treble), repeat keeps -2
	EXPECT(ladder(TUNE_TASTE_TREBLE, TUNE_TYPE_HEADPHONES, a4, 4, NULL, &inc) == -2, "treble down");
	int a5[] = {0, 0}; // no change both up and down: firm, no repeat
	EXPECT(ladder(TUNE_TASTE_BASS, TUNE_TYPE_HEADPHONES, a5, 2, &q, NULL) == 0 && q == 2, "no change, q=%d", q);
	int a6[] = {-1, 1, 0, 0}; // can't tell -> retried at 2 steps; 2 wins; 2 over 3; repeat agrees
	EXPECT(ladder(TUNE_TASTE_BASS, TUNE_TYPE_HEADPHONES, a6, 4, NULL, NULL) == 2, "doubled retry");
	int a7[] = {-1, -1}; // can't tell twice: no change
	EXPECT(ladder(TUNE_TASTE_BASS, TUNE_TYPE_HEADPHONES, a7, 2, NULL, NULL) == 0, "can't tell twice");
	int a8[] = {1, 0}; // speakers' space tops out at 1; the repeat picks "no change": smaller
	EXPECT(ladder(TUNE_TASTE_SPACE, TUNE_TYPE_SPEAKERS, a8, 2, NULL, &inc) == 0 && inc, "speaker space");
	int a9[] = {0}; // warmth cannot go below off: one "no change" is the answer... after its repeat
	int a9r[] = {0, 1};
	(void)a9;
	EXPECT(ladder(TUNE_TASTE_WARMTH, TUNE_TYPE_HEADPHONES, a9r, 2, NULL, &inc) == 0 && inc, "warmth");

	printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
	return failures ? 1 : 0;
}
