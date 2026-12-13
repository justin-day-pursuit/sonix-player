// Checks the guided sound setup's arithmetic (sonix-player/src/system/audio/soundtune.c)
// on a computer, no device needed. Run from the repository root:
//
//     cc -I sonix-player -o /tmp/test-soundtune tools/test-soundtune.c \
//        sonix-player/src/system/audio/soundtune.c && /tmp/test-soundtune
//
// Prints each case and exits non-zero if any expectation fails.

#include <stdio.h>
#include <string.h>

#include "src/system/audio/soundtune.h"

static int failures;

#define EXPECT(cond, ...)                      \
	do {                                       \
		if (!(cond)) {                         \
			printf("  FAIL: " __VA_ARGS__);    \
			printf("\n");                      \
			failures++;                        \
		}                                      \
	} while (0)

static void print_geq(const char *what, const int *g) {
	printf("  %-22s", what);
	for (int b = 0; b < 10; b++) {
		printf(" %+5.1f", g[b] / 10.0);
	}
	printf("\n");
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

int main(void) {
	int zero[TUNE_TASTES] = {0};
	tune_result_t r;
	tune_hearing_t h;

	printf("1. typical hearing, no taste: flat\n");
	fill_normal(&h, -800);
	tune_build(&h, zero, TUNE_TYPE_HEADPHONES, 100, &r);
	print_geq("geq", r.geq_tenths);
	for (int b = 0; b < 10; b++) {
		EXPECT(r.geq_tenths[b] == 0, "band %d is %d", b, r.geq_tenths[b]);
	}
	EXPECT(r.balance_tenths == 0, "balance %d", r.balance_tenths);

	printf("2. 20 dB high-frequency loss at 4k and 8k: lifted by half, capped at 9 dB\n");
	fill_normal(&h, -800);
	for (int e = 0; e < TUNE_EARS; e++) {
		h.threshold_tenths[e][4] += 200; // 4 kHz
		h.threshold_tenths[e][5] += 200; // 8 kHz
	}
	tune_build(&h, zero, TUNE_TYPE_EARBUDS, 100, &r);
	print_geq("geq", r.geq_tenths);
	EXPECT(r.geq_tenths[7] == 90, "4k band %d, want 90 (half of 20 dB = 10, capped to 9)", r.geq_tenths[7]);
	EXPECT(r.geq_tenths[8] == 90, "8k band %d", r.geq_tenths[8]);
	EXPECT(r.geq_tenths[9] == 65, "16k band %d, want 3/4 of 9 dB (6.7) snapped to 6.5", r.geq_tenths[9]);
	EXPECT(r.geq_tenths[5] == 0, "1k band %d", r.geq_tenths[5]);

	printf("3. same loss at 50%% strength\n");
	tune_build(&h, zero, TUNE_TYPE_EARBUDS, 50, &r);
	print_geq("geq", r.geq_tenths);
	EXPECT(r.geq_tenths[7] == 45, "4k band %d, want 45", r.geq_tenths[7]);

	printf("4. speakers ignore the hearing check\n");
	tune_build(&h, zero, TUNE_TYPE_SPEAKERS, 100, &r);
	print_geq("geq", r.geq_tenths);
	EXPECT(r.geq_tenths[7] == 0, "speaker 4k band %d", r.geq_tenths[7]);

	printf("5. left ear 10 dB less sensitive: balance leans left by 5 dB\n");
	fill_normal(&h, -800);
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		h.threshold_tenths[TUNE_EAR_LEFT][f] += 100;
	}
	tune_build(&h, zero, TUNE_TYPE_HEADPHONES, 100, &r);
	printf("  balance %+d tenths\n", r.balance_tenths);
	EXPECT(r.balance_tenths == -50, "balance %d, want -50", r.balance_tenths);

	printf("6. small left/right difference (2 dB) is ignored\n");
	fill_normal(&h, -800);
	for (int f = 0; f < TUNE_TEST_FREQS; f++) {
		h.threshold_tenths[TUNE_EAR_RIGHT][f] += 20;
	}
	tune_build(&h, zero, TUNE_TYPE_HEADPHONES, 100, &r);
	EXPECT(r.balance_tenths == 0, "balance %d", r.balance_tenths);

	printf("7. tastes: bass +2, treble -1, warmth 1, space 2\n");
	int tastes[TUNE_TASTES] = {[TUNE_TASTE_BASS] = 2, [TUNE_TASTE_TREBLE] = -1, [TUNE_TASTE_WARMTH] = 1,
							   [TUNE_TASTE_SPACE] = 2};
	tune_build(NULL, tastes, TUNE_TYPE_HEADPHONES, 100, &r);
	print_geq("geq", r.geq_tenths);
	EXPECT(r.geq_tenths[0] == 60, "31 Hz %d, want +6.0", r.geq_tenths[0]);
	EXPECT(r.geq_tenths[9] == -25, "16k %d, want -2.5", r.geq_tenths[9]);
	EXPECT(r.harmonic_level == 64, "harmonic %d", r.harmonic_level);
	EXPECT(r.crossfeed_level == 75, "crossfeed %d", r.crossfeed_level);
	EXPECT(r.soundfield_width == 100, "soundfield %d", r.soundfield_width);
	tune_build(NULL, tastes, TUNE_TYPE_SPEAKERS, 100, &r);
	EXPECT(r.crossfeed_level == 0 && r.soundfield_width == 150, "speakers: crossfeed %d width %d",
		   r.crossfeed_level, r.soundfield_width);

	printf("8. only two pitches answered: no correction\n");
	memset(&h, 0, sizeof(h));
	h.done = true;
	h.valid[0][0] = h.valid[0][5] = true;
	h.threshold_tenths[0][0] = -500;
	h.threshold_tenths[0][5] = -200;
	tune_build(&h, zero, TUNE_TYPE_HEADPHONES, 100, &r);
	for (int b = 0; b < 10; b++) {
		EXPECT(r.geq_tenths[b] == 0, "band %d is %d", b, r.geq_tenths[b]);
	}

	printf("9. ladder: up, up -> +2; up, no -> +1; no, down -> -1; can't tell -> 0\n");
	tune_ladder_t l;
	tune_ladder_start(&l, TUNE_TASTE_BASS);
	EXPECT(l.step_a == 0 && l.step_b == 1, "round 1 %d vs %d", l.step_a, l.step_b);
	tune_ladder_answer(&l, 1);
	EXPECT(!l.finished && l.step_a == 1 && l.step_b == 2, "round 2 %d vs %d", l.step_a, l.step_b);
	tune_ladder_answer(&l, 1);
	EXPECT(l.finished && l.result == 2, "result %d", l.result);

	tune_ladder_start(&l, TUNE_TASTE_BASS);
	tune_ladder_answer(&l, 1);
	tune_ladder_answer(&l, 0);
	EXPECT(l.finished && l.result == 1, "result %d", l.result);

	tune_ladder_start(&l, TUNE_TASTE_BASS);
	tune_ladder_answer(&l, 0);
	EXPECT(!l.finished && l.step_a == 0 && l.step_b == -1, "round 2 %d vs %d", l.step_a, l.step_b);
	tune_ladder_answer(&l, 1);
	EXPECT(l.finished && l.result == -1, "result %d", l.result);

	tune_ladder_start(&l, TUNE_TASTE_WARMTH); // cannot go below 0
	tune_ladder_answer(&l, -1);
	EXPECT(l.finished && l.result == 0, "warmth result %d finished %d", l.result, l.finished);

	tune_ladder_start(&l, TUNE_TASTE_VOCALS); // tops out at +1
	tune_ladder_answer(&l, 1);
	EXPECT(l.finished && l.result == 1, "vocals result %d", l.result);

	printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
	return failures ? 1 : 0;
}
