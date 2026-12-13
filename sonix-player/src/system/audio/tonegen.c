#include "tonegen.h"

#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "src/system/audio/audio.h"
#include "src/system/core/utils.h"

// 44.1 kHz suits every output the player has; the Bluetooth path resamples if
// the headphones run at 48.
#define RATE 44100
#define CHUNK 441 // 10 ms per write
// A short buffer, so the level the listener taps at is the level they heard
// and not the one a second earlier.
#define BUFFER_MS 60
#define OPEN_TRIES 3

// The beep: 250 ms of tone with 20 ms soft edges so it starts and ends without
// a click (a click is heard long before the tone is), then a gap of a random
// 250 to 650 ms. Every 8 to 10 slots one is a silent catch.
#define BEEP_ON_FRAMES (RATE / 4)
#define GAP_MIN_FRAMES (RATE / 4)
#define GAP_SPREAD_FRAMES (RATE * 2 / 5)
#define BEEP_RAMP_FRAMES (RATE / 50)
#define CATCH_EVERY_MIN 8
#define CATCH_EVERY_SPREAD 3

// The slot log: the latest slots, each with when it is heard.
#define SLOT_LOG 16

#define LEVEL_MIN_TENTHS (-1200)
#define LEVEL_MAX_TENTHS (-60)

// What the page asked for. Read by the thread at each beep's start.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int want_freq = 1000;
static int want_ear = TONE_EAR_BOTH;
static int want_level = -800;
static bool want_on;
static int beeps; // since the pitch or ear last changed
static tone_slot_t slot_log[SLOT_LOG];
static int slot_head, slot_count;

static pthread_t thread;
static volatile bool live, stop_flag, ready, failed;

// A random number in [-1, 1) with a triangular spread: TPDF dither. Added to
// the 16-bit output, it lets a tone far quieter than the last bit still come
// out as a tone, under a hiss too faint to hear, instead of being rounded away
// into a buzz or silence.
static uint32_t rng = 22222;
static float tpdf(void) {
	rng = rng * 1664525u + 1013904223u;
	float a = (float)(rng >> 8) / 16777216.0f;
	rng = rng * 1664525u + 1013904223u;
	float b = (float)(rng >> 8) / 16777216.0f;
	return a - b;
}

unsigned tonegen_now_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned)(ts.tv_sec * 1000u + (unsigned)(ts.tv_nsec / 1000000));
}

bool tonegen_slot_for_tap(unsigned tap_ms, int min_delay_ms, int max_delay_ms, tone_slot_t *out) {
	bool found = false;
	pthread_mutex_lock(&lock);
	// Newest first: the latest slot that began early enough to be the one heard.
	for (int i = 0; i < slot_count && !found; i++) {
		const tone_slot_t *s = &slot_log[(slot_head - 1 - i + SLOT_LOG) % SLOT_LOG];
		int age = (int)(tap_ms - s->onset_ms);
		if (age >= min_delay_ms) {
			if (age <= max_delay_ms) {
				*out = *s;
				found = true;
			}
			break; // older slots are older still
		}
	}
	pthread_mutex_unlock(&lock);
	return found;
}

static void *tone_main(void *unused) {
	(void)unused;

	// Bluetooth takes 16-bit (bluealsa); the DAC and USB take 32-bit, which
	// keeps even a -110 dBFS tone a clean sine without needing dither.
	bool bt = audio_output_is_bluetooth();
	int bits = bt ? 16 : 32;

	bool open = false;
	for (int tries = 0; tries < OPEN_TRIES && !stop_flag && !open; tries++) {
		open = audio_external_begin_yielding(RATE, 2, bits, BUFFER_MS);
		if (!open && bits == 32) {
			bits = 16; // a device that refuses 32-bit gets 16 with dither
			open = audio_external_begin_yielding(RATE, 2, bits, BUFFER_MS);
		}
	}
	if (!open) {
		fprintf(stderr, "tonegen: no output to play the test tones on\n");
		failed = true;
		live = false;
		return NULL;
	}
	thread_be_realtime("tonegen", 10);
	ready = true;
	printf("tonegen: playing test tones (%d-bit)\n", bits);

	int32_t out32[CHUNK * 2];
	int16_t out16[CHUNK * 2];
	int slot_pos = 0, slot_len = 0; // frames into the current slot, and its length
	int until_catch = CATCH_EVERY_MIN + rand() % CATCH_EVERY_SPREAD;
	double phase = 0.0;
	// The beep in progress, fixed at its start.
	int beep_freq = 1000, beep_ear = TONE_EAR_BOTH;
	double beep_amp = 0.0;

	while (!stop_flag) {
		if (audio_external_wanted()) {
			printf("tonegen: music wants the output; stopping the tones\n");
			break;
		}
		for (int f = 0; f < CHUNK; f++, slot_pos++) {
			if (slot_pos >= slot_len) {
				// A new slot: take the page's latest wishes, and log it with
				// when it will be heard -- one buffer from now, since the
				// write below keeps the buffer full.
				slot_pos = 0;
				slot_len = BEEP_ON_FRAMES + GAP_MIN_FRAMES + rand() % GAP_SPREAD_FRAMES;
				pthread_mutex_lock(&lock);
				beep_freq = want_freq;
				beep_ear = want_ear;
				beep_amp = 0.0;
				if (want_on) {
					bool catch_slot = --until_catch <= 0;
					if (catch_slot) {
						until_catch = CATCH_EVERY_MIN + rand() % CATCH_EVERY_SPREAD;
					} else {
						beep_amp = pow(10.0, want_level / 200.0);
						beeps++;
					}
					tone_slot_t *s = &slot_log[slot_head];
					s->onset_ms = tonegen_now_ms() + BUFFER_MS;
					s->level = want_level;
					s->catch_slot = catch_slot;
					s->beep_no = beeps;
					slot_head = (slot_head + 1) % SLOT_LOG;
					if (slot_count < SLOT_LOG) {
						slot_count++;
					}
				}
				pthread_mutex_unlock(&lock);
				phase = 0.0; // every beep starts from zero, for a clean onset
			}
			int in_period = slot_pos;

			double s = 0.0;
			if (in_period < BEEP_ON_FRAMES && beep_amp > 0.0) {
				// Raised-cosine edges at both ends of the beep.
				double env = 1.0;
				if (in_period < BEEP_RAMP_FRAMES) {
					env = 0.5 - 0.5 * cos(M_PI * in_period / BEEP_RAMP_FRAMES);
				} else if (in_period > BEEP_ON_FRAMES - BEEP_RAMP_FRAMES) {
					env = 0.5 - 0.5 * cos(M_PI * (BEEP_ON_FRAMES - in_period) / BEEP_RAMP_FRAMES);
				}
				s = beep_amp * env * sin(phase);
				phase += 2.0 * M_PI * beep_freq / RATE;
				if (phase > 2.0 * M_PI) {
					phase -= 2.0 * M_PI;
				}
			}
			double l = beep_ear == TONE_EAR_RIGHT ? 0.0 : s;
			double r = beep_ear == TONE_EAR_LEFT ? 0.0 : s;
			if (bits == 32) {
				out32[f * 2] = (int32_t)(l * 2147483000.0);
				out32[f * 2 + 1] = (int32_t)(r * 2147483000.0);
			} else {
				// Dither only where there is a tone: the silent ear and the
				// gaps stay true digital silence.
				float dl = l != 0.0 ? tpdf() : 0.0f;
				float dr = r != 0.0 ? tpdf() : 0.0f;
				out16[f * 2] = (int16_t)lrint(l * 32767.0 + dl);
				out16[f * 2 + 1] = (int16_t)lrint(r * 32767.0 + dr);
			}
		}
		// Paced by the PCM: the write blocks until there is room.
		if (audio_external_write(bits == 32 ? (const void *)out32 : (const void *)out16, CHUNK) < 0) {
			usleep(10 * 1000);
		}
	}

	ready = false;
	audio_external_end();
	live = false;
	return NULL;
}

bool tonegen_start(void) {
	if (live) {
		return false;
	}
	if (thread) {
		// The last run ended on its own (no output, or music took it back):
		// collect its thread before starting another.
		pthread_join(thread, NULL);
		thread = 0;
	}
	stop_flag = false;
	ready = false;
	failed = false;
	live = true;
	pthread_mutex_lock(&lock);
	slot_head = slot_count = 0;
	pthread_mutex_unlock(&lock);
	if (pthread_create(&thread, NULL, tone_main, NULL) != 0) {
		live = false;
		failed = true;
		return false;
	}
	return true;
}

void tonegen_stop(void) {
	pthread_mutex_lock(&lock);
	want_on = false;
	pthread_mutex_unlock(&lock);
	if (thread) {
		stop_flag = true;
		pthread_join(thread, NULL);
		thread = 0;
	}
	ready = false;
	live = false;
}

bool tonegen_ready(void) { return ready; }
bool tonegen_failed(void) { return failed; }

void tonegen_set(int freq_hz, int ear, int level_tenths, bool on) {
	if (level_tenths < LEVEL_MIN_TENTHS) {
		level_tenths = LEVEL_MIN_TENTHS;
	} else if (level_tenths > LEVEL_MAX_TENTHS) {
		level_tenths = LEVEL_MAX_TENTHS;
	}
	pthread_mutex_lock(&lock);
	if (freq_hz != want_freq || ear != want_ear) {
		beeps = 0; // a new pitch or ear starts a new count
	}
	want_freq = freq_hz;
	want_ear = ear;
	want_level = level_tenths;
	want_on = on;
	pthread_mutex_unlock(&lock);
}

int tonegen_beeps(void) {
	pthread_mutex_lock(&lock);
	int n = beeps;
	pthread_mutex_unlock(&lock);
	return n;
}

