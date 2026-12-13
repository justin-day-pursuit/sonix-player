// The Harmonic Controller: see harmonic.h for what it does and why.
//
// Maintenance notes:
//   - The setting is two integers in the config file, [harmonic] enabled and
//     level. They are read the first time anything here is asked (load_once),
//     which is always after config_init() in main.c.
//   - The audio thread reads `enabled` and `level` without a lock, the same as
//     balance and soundfield in eq.c: each is one int, written whole by the
//     settings page, and a block played with the old value is harmless.
//   - The DC blocker keeps two numbers per channel between blocks. A new
//     stream should start it clean (harmonic_reset()).

#include "harmonic.h"

#include <pthread.h>

#include "src/system/core/config.h"

// The shaper's denominator. A power of two so the arithmetic is exact, and well
// above the top level so the negative half is never turned off altogether. The
// Hiby-R1-Mod listened its way to this value (512 was too harsh).
#define SHAPE_SCALE 1024

// Where the DC blocker starts letting sound through. Low enough to leave every
// audible frequency alone, high enough to settle in well under a second.
#define DC_BLOCK_HZ 3.0f

// Mono and stereo only; that is all the player hands over.
#define MAX_CHANNELS 2

// Spelled out rather than M_PI, which depends on how the C library was asked
// for (and nothing else in the player uses it).
#define PI_F 3.14159265f

// Float to the nearest integer, halves away from zero: the same rounding the
// equaliser uses (eq.c), with no library call.
#define ROUND_HALF_AWAY(x) ((x) >= 0.0f ? (x) + 0.5f : (x) - 0.5f)

static volatile int enabled;
static volatile int level = HARMONIC_LEVEL_DEFAULT;

// The DC blocker, y[n] = x[n] - x[n-1] + r * y[n-1], one per channel.
static float prev_in[MAX_CHANNELS];
static float prev_out[MAX_CHANNELS];
static float pole;	   // r above, for `pole_rate`
static int pole_rate; // the sample rate `pole` was worked out for

static pthread_once_t loaded = PTHREAD_ONCE_INIT;

static int clamp_level(int value) {
	if (value < HARMONIC_LEVEL_MIN) {
		return HARMONIC_LEVEL_MIN;
	}
	if (value > HARMONIC_LEVEL_MAX) {
		return HARMONIC_LEVEL_MAX;
	}
	return value;
}

// Reads the saved setting. Once, on first use.
static void load(void) {
	enabled = config_get_int("harmonic", "enabled", 0) != 0;
	level = clamp_level((int)config_get_int("harmonic", "level", HARMONIC_LEVEL_DEFAULT));
}

static void load_once(void) { pthread_once(&loaded, load); }

void harmonic_set_enabled(bool on) {
	load_once();
	enabled = on ? 1 : 0;
	config_set_int("harmonic", "enabled", enabled);
	config_save();
}

bool harmonic_get_enabled(void) {
	load_once();
	return enabled != 0;
}

void harmonic_set_level(int value) {
	load_once();
	level = clamp_level(value);
	config_set_int("harmonic", "level", level);
	config_save();
}

int harmonic_get_level(void) {
	load_once();
	return level;
}

// For a full-scale sine, turning the negative half down by k = level / 1024
// adds a 2nd harmonic of (2 / 3pi) * k and takes k / 2 off the fundamental, so
// relative to what is left of the fundamental:
//     h2 = 0.2122 * k / (1 - k / 2) = 4244 * level / (2048 - level)  [0.01 %]
int harmonic_level_h2_hundredths(int value) {
	value = clamp_level(value);
	return (int)((4244L * value) / (2048 - value));
}

void harmonic_reset(void) {
	for (int c = 0; c < MAX_CHANNELS; c++) {
		prev_in[c] = 0.0f;
		prev_out[c] = 0.0f;
	}
}

// The blocker's coefficient for this rate, worked out again only when the rate
// changes. A new rate is a new stream, so its memory starts clean too.
static void pole_for(int sample_rate) {
	if (sample_rate == pole_rate) {
		return;
	}
	pole = 1.0f - (2.0f * PI_F * DC_BLOCK_HZ / (float)sample_rate);
	pole_rate = sample_rate;
	harmonic_reset();
}

// Whether this block is worth touching at all.
static bool active(int frame_count, int channels, int sample_rate) {
	load_once();
	return enabled && level > 0 && frame_count > 0 && channels >= 1 && channels <= MAX_CHANNELS &&
		   sample_rate > 0;
}

// One sample through the shaper and the blocker, in float. `ch` picks the
// blocker's memory.
static inline float shape(float x, float gain, int ch) {
	if (x < 0.0f) {
		x *= gain;
	}
	float y = x - prev_in[ch] + pole * prev_out[ch];
	prev_in[ch] = x;
	// Silence lets y decay towards zero for ever; long before it gets there it
	// becomes a denormal, which this CPU's FPU handles in slow software. Snap it
	// to zero first: it is far below anything a DAC can reproduce.
	if (y > -1e-12f && y < 1e-12f) {
		y = 0.0f;
	}
	prev_out[ch] = y;
	return y;
}

void harmonic_process(short *frames, int frame_count, int channels, int sample_rate) {
	if (!frames || !active(frame_count, channels, sample_rate)) {
		return;
	}
	pole_for(sample_rate);
	float gain = (float)(SHAPE_SCALE - level) / (float)SHAPE_SCALE;

	int samples = frame_count * channels;
	for (int i = 0; i < samples; i++) {
		float y = shape((float)frames[i], gain, i % channels);
		// Turning one half down cannot overflow; the blocker can overshoot a
		// little on a sudden step, so the result is held inside the range.
		if (y > 32767.0f) {
			y = 32767.0f;
		} else if (y < -32768.0f) {
			y = -32768.0f;
		}
		frames[i] = (short)ROUND_HALF_AWAY(y);
	}
}

void harmonic_process_s32(int32_t *frames, int frame_count, int channels, int sample_rate) {
	if (!frames || !active(frame_count, channels, sample_rate)) {
		return;
	}
	pole_for(sample_rate);
	float gain = (float)(SHAPE_SCALE - level) / (float)SHAPE_SCALE;

	// Float carries 24 bits of precision, which is all the audio a 32-bit word
	// holds here (16- or 24-bit sources, left-justified) -- the same float
	// chain the equaliser runs these samples through.
	int samples = frame_count * channels;
	for (int i = 0; i < samples; i++) {
		float y = shape((float)frames[i], gain, i % channels);
		// 2147483520 is the largest float below 2^31: rounding it up stays in
		// range, which 2^31 itself would not.
		if (y > 2147483520.0f) {
			y = 2147483520.0f;
		} else if (y < -2147483520.0f) {
			y = -2147483520.0f;
		}
		frames[i] = (int32_t)ROUND_HALF_AWAY(y);
	}
}
