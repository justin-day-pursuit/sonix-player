#include "profilewizard.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/audio/profilepage.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/system/audio/alsa-controls.h"
#include "src/system/audio/audio.h"
#include "src/system/audio/eq.h"
#include "src/system/audio/soundprofile.h"
#include "src/system/audio/soundtune.h"
#include "src/system/audio/tonegen.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"

// ---------------------------------------------------------------------------
// The steps, in order. Back goes one step back; back from the first leaves.
// ---------------------------------------------------------------------------

typedef enum {
	STEP_INTRO = 0,
	STEP_TYPE,
	STEP_VOLUME,
	STEP_HEARING_INTRO,
	STEP_HEARING,
	STEP_TASTE,
	STEP_REVIEW,
} step_t;

// The hearing check. Levels are tenths of a dB below full scale.
#define H_START_LEVEL (-1050)	// the very first tone: below hearing at any normal volume
#define H_MIN_LEVEL (-1200)		// the quietest start a restart may go down to
#define H_MAX_LEVEL (-200)		// never louder than -20 dBFS: a safety ceiling, not a test level
#define H_WARMUP_LEVEL (-450)	// the warm-up's clearly audible beeps
#define H_WARMUP_TAPS 4			// warm-up taps that set the tap-delay window
#define H_DEFAULT_MIN_DELAY 150 // the window's opening without a warm-up, ms after a beep
#define H_RESPONSE_WINDOW 1000	// how long the window stays open, ms
#define H_STEP_COARSE 50		// the coarse pass rises 5 dB a beep, to find the area quickly
#define H_STEP_FINE 25			// fine passes rise 2.5 dB a beep; finer gains under 0.2 dB
#define H_FINE_PASSES 3			// fine passes per pitch, combined by their median
#define H_BELOW_FINE 150		// fine passes start 15 dB under the coarse answer
#define H_BELOW_NEXT 200		// the next pitch's coarse pass starts 20 dB under the last result
#define H_AGREE 100				// fine answers within 10 dB of each other are trusted
#define H_BEEPS_AT_MAX 3		// beeps at the ceiling with no tap: the pitch is marked not heard
#define H_GAP_MS 900			// silence between two trials, so the next one cannot be anticipated
#define H_TICK_MS 50

// The A/B pairs' shared clip guard sits this far below the bigger boost of the
// two: neighbouring bands overlap and a curve can peak a little above its
// highest band.
#define T_GUARD_MARGIN 20

// The order the pitches are tested in: 1 kHz first, the easiest to hear and
// the one audiologists start from, then up, then down. Indices into
// tune_test_freq.
static const int H_ORDER[TUNE_TEST_FREQS] = {2, 3, 4, 5, 1, 0};

// The listening choices, in the order they are asked.
// Vocals last: the weakest evidence of the five, and it can be skipped.
static const tune_taste_t TASTE_ORDER[TUNE_TASTES] = {TUNE_TASTE_BASS, TUNE_TASTE_TREBLE, TUNE_TASTE_WARMTH,
													   TUNE_TASTE_SPACE, TUNE_TASTE_VOCALS};
// The line under each question, saying what to listen for.
static const char *const TASTE_NOTE[TUNE_TASTES] = {
	[TUNE_TASTE_BASS] = "soundprofile_taste_bass_note",		[TUNE_TASTE_TREBLE] = "soundprofile_taste_treble_note",
	[TUNE_TASTE_VOCALS] = "soundprofile_taste_vocals_note", [TUNE_TASTE_WARMTH] = "soundprofile_taste_warmth_note",
	[TUNE_TASTE_SPACE] = "soundprofile_taste_space_note",
};
static const char *const TASTE_TAG[TUNE_TASTES] = {
	[TUNE_TASTE_BASS] = "soundprofile_taste_bass",		 [TUNE_TASTE_TREBLE] = "soundprofile_taste_treble",
	[TUNE_TASTE_VOCALS] = "soundprofile_taste_vocals",	 [TUNE_TASTE_WARMTH] = "soundprofile_taste_warmth",
	[TUNE_TASTE_SPACE] = "soundprofile_taste_space",
};

static gui_config_t *config;
static lv_obj_t *screen, *list;
static lv_timer_t *timer;

// Everything the setup has gathered.
static struct {
	bool running;
	bool saved;
	step_t step;
	sp_route_t route;
	int type; // tune_type_t
	sound_settings_t start; // the sound before the setup: put back on leaving, and the base of the result
	bool start_changed;		// whether the setup has changed the sound yet
	tune_hearing_t hearing;
	int tastes[TUNE_TASTES];
	int strength;
	char name[SOUNDPROFILE_NAME_MAX + 1];
	char again[SOUNDPROFILE_NAME_MAX + 1]; // the profile being set up again, if any
	bool bind;
	bool apply_balance;		// the listener turned on the suggested balance
	bool music_was_playing; // before the hearing check paused it
	int false_taps;			// taps in silent catch slots during the hearing check
	int inconsistent;		// choices whose repeat disagreed with the first answer
} wz;

// The hearing check in progress.
static struct {
	bool warmup;			  // measuring the tap delay first
	int warm_n, warm_mark;	  // warm-up taps so far; tonegen_beeps() when it began
	int warm_delay[H_WARMUP_TAPS];
	int min_delay, max_delay; // where after a beep a tap may land to answer it, ms
	int volume;				  // the volume the check runs at
	int ear, order;			  // which ear, and which entry of H_ORDER
	int pass;				  // 0 coarse, then 1..H_FINE_PASSES (+1 extra)
	bool extra;				  // the extra pass for scattered answers is running
	int level, step;		  // the level the next beep plays at, and how much each beep adds
	int start;				  // where this trial began
	int mark;				  // tonegen_beeps() when this trial's beeps began, -1 in the gap
	int seen;				  // the beep count last looked at
	int at_max;				  // beeps played at the ceiling
	int restarts;			  // trials begun again because the first beep was already heard
	int coarse;				  // the coarse pass's answer
	int answer[H_FINE_PASSES + 2];
	int last_result;		  // this ear's previous pitch, to start the next one near it
	uint32_t wait_until;	  // a silent gap before the next trial, lv_tick time
	lv_obj_t *status, *bar;
} hc;

// The listening choice in progress.
static struct {
	int index;		// into TASTE_ORDER
	tune_ladder_t ladder;
	bool swapped;	// Option 1 is step_b instead of step_a
	bool last_swapped;
	int selected;	// 0 = Option 1, 1 = Option 2
	lv_obj_t *opt[2];
} tc;

// The review page's live parts.
static struct {
	lv_obj_t *bars, *strength_value, *strength_slider, *name_value, *bind_switch, *balance_switch;
} rv;

bool profilewizard_running(void) { return wz.running; }

static void show_step(step_t step);

// Step changes and new rounds rebuild the page's list, and most of them are
// asked for by a button IN that list. Deleting a button from inside its own
// click is not safe in LVGL, so the rebuild runs a moment later, on the next
// pass of the interface loop (lv_async_call, on this thread only).
static void t_build_round(void);
static step_t pending_step;
static bool pending_round;

static void go_async(void *user) {
	(void)user;
	if (!wz.running) {
		return;
	}
	if (pending_round) {
		pending_round = false;
		t_build_round();
		return;
	}
	show_step(pending_step);
}

static void go(step_t step) {
	pending_step = step;
	pending_round = false;
	lv_async_call(go_async, NULL);
}

static void next_round(void) {
	pending_round = true;
	lv_async_call(go_async, NULL);
}

// ---------------------------------------------------------------------------
// building blocks
// ---------------------------------------------------------------------------

static lv_obj_t *add_text(const char *text, const lv_font_t *font, bool dim) {
	lv_obj_t *l = lv_label_create(list);
	lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(l, lv_pct(100));
	lv_obj_add_style(l, dim ? &theme_style_text_dim : &theme_style_text, 0);
	lv_obj_set_style_text_font(l, font, 0);
	lv_label_set_text(l, text);
	return l;
}

// A full-width button. Accent for the way forward, quiet for the rest.
static lv_obj_t *add_button(lv_obj_t *parent, const char *tag, bool accent, lv_event_cb_t cb, void *user) {
	lv_obj_t *b = lv_btn_create(parent);
	lv_obj_set_size(b, lv_pct(100), 64);
	lv_obj_set_style_radius(b, 14, 0);
	lv_obj_set_style_border_width(b, 0, 0);
	lv_obj_set_style_shadow_width(b, 0, 0);
	if (accent) {
		lv_obj_set_style_bg_color(b, theme()->accent, 0);
		lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
	} else {
		lv_obj_add_style(b, &theme_style_switch, 0);
	}
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
	lv_obj_t *l = lv_label_create(b);
	lv_label_set_text(l, tr(tag));
	lv_obj_set_style_text_font(l, &font_ui_24, 0);
	lv_obj_set_style_text_color(l, accent ? lv_color_white() : theme()->text_primary, 0);
	lv_obj_center(l);
	return b;
}

// Paints a choice button as picked or not.
static void paint_choice(lv_obj_t *b, bool picked) {
	lv_obj_set_style_bg_color(b, picked ? theme()->accent : theme()->surface, 0);
	lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
	lv_obj_t *l = lv_obj_get_child(b, 0);
	if (l) {
		lv_obj_set_style_text_color(l, picked ? lv_color_white() : theme()->text_primary, 0);
	}
}

// "Step 2 of 5" above each page. The hearing pages are left out of the count
// for speakers, which skip them.
static void add_step_header(void) {
	bool hearing = tune_hearing_applies((tune_type_t)wz.type);
	int total = hearing ? 5 : 4;
	int n;
	switch (wz.step) {
	case STEP_INTRO:
	case STEP_TYPE:
		n = 1;
		break;
	case STEP_VOLUME:
		n = 2;
		break;
	case STEP_HEARING_INTRO:
	case STEP_HEARING:
		n = 3;
		break;
	case STEP_TASTE:
		n = hearing ? 4 : 3;
		break;
	default:
		n = total;
	}
	char text[64];
	snprintf(text, sizeof(text), tr("soundprofile_step"), n, total);
	add_text(text, &font_ui_20, true);
}

// The sound the setup would make from these listening choices, put in place.
static void apply_tastes(const int tastes[TUNE_TASTES]) {
	tune_result_t r;
	tune_build(&wz.hearing, tastes, (tune_type_t)wz.type, wz.strength, &r);
	sound_settings_t s;
	soundprofile_compose(&wz.start, &r, wz.apply_balance, &s);
	soundprofile_apply_settings(&s);
	wz.start_changed = true;
}

// A play/pause button and a line saying what is loaded, for the steps that need
// the listener's own music.
static lv_obj_t *music_line;

static void refresh_music_line(void) {
	if (!music_line) {
		return;
	}
	char path[512];
	audio_get_current_file(path, sizeof(path));
	if (!path[0]) {
		lv_label_set_text(music_line, tr("soundprofile_no_music"));
		return;
	}
	const char *base = strrchr(path, '/');
	char text[300];
	snprintf(text, sizeof(text), tr(audio_get_status() == AUDIO_STATUS_PLAYING ? "soundprofile_playing"
																				: "soundprofile_paused"),
			 base ? base + 1 : path);
	lv_label_set_text(music_line, text);
}

static void play_pause_cb(lv_event_t *e) {
	(void)e;
	player_key_play_pause();
	refresh_music_line();
}

static void add_music_controls(void) {
	music_line = add_text("", &font_ui_22, true);
	add_button(list, "soundprofile_play_pause", false, play_pause_cb, NULL);
	refresh_music_line();
}

// ---------------------------------------------------------------------------
// leaving
// ---------------------------------------------------------------------------

// Everything the setup started is stopped, and unless it was saved the sound
// goes back to how it was.
static void finish(void) {
	if (!wz.running) {
		return;
	}
	wz.running = false;
	lv_timer_pause(timer);
	tonegen_stop();
	eq_hold_pregain(false, 0);
	if (!wz.saved && wz.start_changed) {
		soundprofile_apply_settings(&wz.start);
	}
	config_hold_saves(false);
	soundprofile_pause(false);
	music_line = NULL;
}

// Back walks the steps; from the first step it leaves.
static step_t previous_step(void) {
	switch (wz.step) {
	case STEP_TYPE:
		return STEP_INTRO;
	case STEP_VOLUME:
		return STEP_TYPE;
	case STEP_HEARING_INTRO:
		return STEP_VOLUME;
	case STEP_HEARING:
		return STEP_HEARING_INTRO;
	case STEP_TASTE:
		return tune_hearing_applies((tune_type_t)wz.type) ? STEP_HEARING_INTRO : STEP_VOLUME;
	case STEP_REVIEW:
		return STEP_TASTE;
	default:
		return STEP_INTRO;
	}
}

static bool back_guard(void) {
	if (!wz.running || wz.step == STEP_INTRO) {
		return false; // leave the page; the unload below tidies up
	}
	if (wz.step == STEP_HEARING) {
		tonegen_stop();
	}
	go(previous_step());
	return true;
}

static bool back_peek(void) { return wz.running && wz.step != STEP_INTRO; }

static void unloaded_cb(lv_event_t *e) {
	(void)e;
	finish(); // by back, a menu key, or after saving: the same tidy-up
}

// ---------------------------------------------------------------------------
// 1. intro and device type
// ---------------------------------------------------------------------------

static void next_cb(lv_event_t *e) {
	go((step_t)(intptr_t)lv_event_get_user_data(e));
}

static void build_intro(void) {
	char words[SOUNDPROFILE_LABEL_MAX], line[300];
	switch (wz.route.kind) {
	case SP_ROUTE_WIRED:
		snprintf(words, sizeof(words), "%s", tr("soundprofile_route_wired"));
		break;
	case SP_ROUTE_LINEOUT:
		snprintf(words, sizeof(words), "%s", tr("soundprofile_route_lineout"));
		break;
	default:
		snprintf(words, sizeof(words), "%s", wz.route.label[0] ? wz.route.label : wz.route.key);
	}
	add_text(tr("soundprofile_intro"), &font_ui_24, false);
	snprintf(line, sizeof(line), tr("soundprofile_tuning_for"), words);
	add_text(line, &font_ui_24_bold, false);
	add_text(tr("soundprofile_intro_note"), &font_ui_22, true);
	add_button(list, "soundprofile_begin", true, next_cb, (void *)(intptr_t)STEP_TYPE);
}

static lv_obj_t *type_buttons[TUNE_TYPES];
static const char *const TYPE_TAG[TUNE_TYPES] = {"soundprofile_type_earbuds", "soundprofile_type_headphones",
												 "soundprofile_type_speakers"};

static void type_cb(lv_event_t *e) {
	wz.type = (int)(intptr_t)lv_event_get_user_data(e);
	for (int t = 0; t < TUNE_TYPES; t++) {
		paint_choice(type_buttons[t], t == wz.type);
	}
}

static void build_type(void) {
	add_step_header();
	add_text(tr("soundprofile_type_question"), &font_ui_24, false);
	for (int t = 0; t < TUNE_TYPES; t++) {
		type_buttons[t] = add_button(list, TYPE_TAG[t], false, type_cb, (void *)(intptr_t)t);
		lv_obj_set_height(type_buttons[t], 76);
		paint_choice(type_buttons[t], t == wz.type);
	}
	add_text(tr("soundprofile_type_note"), &font_ui_22, true);
	add_button(list, "soundprofile_next", true, next_cb, (void *)(intptr_t)STEP_VOLUME);
}

// ---------------------------------------------------------------------------
// 2. volume
// ---------------------------------------------------------------------------

static void volume_next_cb(lv_event_t *e) {
	(void)e;
	go(tune_hearing_applies((tune_type_t)wz.type) ? STEP_HEARING_INTRO : STEP_TASTE);
}

static void build_volume(void) {
	add_step_header();
	add_text(tr("soundprofile_volume_title"), &font_ui_24, false);
	add_text(tr("soundprofile_volume_note"), &font_ui_22, true);
	add_music_controls();
	add_button(list, "soundprofile_next", true, volume_next_cb, NULL);
}

// ---------------------------------------------------------------------------
// 3. the hearing check
//
// Shaped by what research on home hearing tests found
// (docs/sound-tuning-research.md):
//   - pulsed beeps, which people find easier and guess on less;
//   - a short warm-up at a clearly audible level that measures how long this
//     listener takes to tap, so each tap is credited to the beep it answers
//     and not to the one playing when the finger lands;
//   - per pitch, one coarse pass in 5 dB steps to find the area, then three
//     fine passes in 2.5 dB steps, combined by their median; one more if they
//     spread over 10 dB, and the pitch is left out if they still disagree;
//   - random gaps and silent "catch" slots (tonegen.c): a tap in silence is a
//     guess, and that pass starts again;
//   - 250 Hz last, the pitch room noise and a loose fit disturb most;
//   - the volume must not move: if it does, the check starts again.
// ---------------------------------------------------------------------------

static void skip_hearing_cb(lv_event_t *e) {
	(void)e;
	memset(&wz.hearing, 0, sizeof(wz.hearing));
	go(STEP_TASTE);
}

static void build_hearing_intro(void) {
	add_step_header();
	add_text(tr("soundprofile_hearing_title"), &font_ui_24, false);
	add_text(tr("soundprofile_hearing_note"), &font_ui_22, true);
	add_button(list, "soundprofile_hearing_start", true, next_cb, (void *)(intptr_t)STEP_HEARING);
	add_button(list, "soundprofile_skip", false, skip_hearing_cb, NULL);
}

static int h_freq(void) { return tune_test_freq[H_ORDER[hc.order]]; }
static int h_ear(void) { return hc.ear == TUNE_EAR_LEFT ? TONE_EAR_LEFT : TONE_EAR_RIGHT; }

static void h_paint_status(void) {
	if (!hc.status) {
		return;
	}
	char text[160];
	if (!tonegen_ready()) {
		snprintf(text, sizeof(text), "%s",
				 tr(tonegen_failed() ? "soundprofile_tones_failed" : "soundprofile_getting_ready"));
	} else if (hc.warmup) {
		snprintf(text, sizeof(text), "%s", tr("soundprofile_warmup_status"));
	} else {
		snprintf(text, sizeof(text), tr("soundprofile_hearing_status"),
				 tr(hc.ear == TUNE_EAR_LEFT ? "soundprofile_left_ear" : "soundprofile_right_ear"), h_freq());
	}
	lv_label_set_text(hc.status, text);
	lv_bar_set_value(hc.bar, hc.warmup ? 0 : hc.ear * TUNE_TEST_FREQS + hc.order, LV_ANIM_OFF);
}

// Begins a rising tone at `start`, after a short silent gap. A few decibels of
// randomness in the start keeps the listener from tapping on a count.
static void h_begin_trial(int start, int step) {
	start += (rand() % 5 - 2) * 10;
	if (start < H_MIN_LEVEL) {
		start = H_MIN_LEVEL;
	}
	if (start > H_MAX_LEVEL - 200) {
		start = H_MAX_LEVEL - 200;
	}
	hc.start = start;
	hc.level = start;
	hc.step = step;
	hc.at_max = 0;
	tonegen_set(h_freq(), h_ear(), hc.level, false);
	hc.wait_until = lv_tick_get() + H_GAP_MS;
	hc.mark = -1; // set when the gap ends and the beeps start
}

// The pitch's first, coarse pass.
static void h_begin_pitch(int start) {
	hc.pass = 0;
	hc.restarts = 0;
	hc.extra = false;
	h_paint_status();
	h_begin_trial(start, H_STEP_COARSE);
}

// Starts the whole check: the warm-up first, at 1 kHz in both ears.
static void h_begin_check(void) {
	memset(&wz.hearing, 0, sizeof(wz.hearing));
	hc.ear = 0;
	hc.order = 0;
	hc.warmup = true;
	hc.warm_n = 0;
	hc.min_delay = H_DEFAULT_MIN_DELAY;
	hc.max_delay = H_DEFAULT_MIN_DELAY + H_RESPONSE_WINDOW;
	hc.last_result = H_START_LEVEL + H_BELOW_NEXT;
	hc.volume = get_volume_percent();
	tonegen_set(1000, TONE_EAR_BOTH, H_WARMUP_LEVEL, true);
	hc.warm_mark = tonegen_beeps();
	h_paint_status();
}

// The warm-up is over: the listener's tap delay sets the window a tap may land
// in after the beep it answers.
static void h_end_warmup(void) {
	hc.warmup = false;
	if (hc.warm_n >= 3) {
		int d[H_WARMUP_TAPS];
		memcpy(d, hc.warm_delay, sizeof(int) * (size_t)hc.warm_n);
		for (int i = 1; i < hc.warm_n; i++) { // a tiny insertion sort
			for (int j = i; j > 0 && d[j - 1] > d[j]; j--) {
				int t = d[j];
				d[j] = d[j - 1];
				d[j - 1] = t;
			}
		}
		int typical = d[hc.warm_n / 2];
		// Quieter beeps take a little longer to answer than clear ones, so the
		// window opens a quarter second before the typical delay and stays open
		// a second.
		hc.min_delay = typical - 250;
		if (hc.min_delay < 100) {
			hc.min_delay = 100;
		} else if (hc.min_delay > 700) {
			hc.min_delay = 700;
		}
		hc.max_delay = hc.min_delay + H_RESPONSE_WINDOW;
	}
	printf("profilewizard: tap delay window %d..%d ms (%d warm-up taps)\n", hc.min_delay, hc.max_delay, hc.warm_n);
	h_begin_pitch(H_START_LEVEL);
}

// The next pitch, or the next ear, or the end of the check.
static void h_next_pitch(void) {
	hc.order++;
	if (hc.order >= TUNE_TEST_FREQS) {
		hc.order = 0;
		hc.ear++;
		if (hc.ear >= TUNE_EARS) {
			tonegen_stop();
			wz.hearing.done = true;
			go(STEP_TASTE);
			return;
		}
		// The second ear starts near where the first ear's 1 kHz answer was.
		int first = H_ORDER[0];
		hc.last_result = wz.hearing.valid[TUNE_EAR_LEFT][first] ? wz.hearing.threshold_tenths[TUNE_EAR_LEFT][first]
																: H_START_LEVEL + H_BELOW_NEXT;
	}
	h_begin_pitch(hc.last_result - H_BELOW_NEXT);
}

static void h_record(bool heard, int level) {
	int f = H_ORDER[hc.order];
	wz.hearing.valid[hc.ear][f] = heard;
	if (heard) {
		wz.hearing.threshold_tenths[hc.ear][f] = level;
		hc.last_result = level;
	}
	h_next_pitch();
}

static void sort_ints(int *v, int n) {
	for (int i = 1; i < n; i++) {
		for (int j = i; j > 0 && v[j - 1] > v[j]; j--) {
			int t = v[j];
			v[j] = v[j - 1];
			v[j - 1] = t;
		}
	}
}

// One pass answered at `heard`.
static void h_pass_done(int heard) {
	hc.answer[hc.pass] = heard;
	if (hc.pass == 0) {
		hc.coarse = heard; // the area found; the fine passes start below it
	}
	int fine_done = hc.pass; // fine passes are 1..H_FINE_PASSES (+1 extra)
	if (fine_done < H_FINE_PASSES) {
		hc.pass++;
		hc.restarts = 0;
		h_begin_trial(hc.coarse - H_BELOW_FINE, H_STEP_FINE);
		return;
	}

	int v[H_FINE_PASSES + 1];
	int n = fine_done;
	memcpy(v, &hc.answer[1], sizeof(int) * (size_t)n);
	sort_ints(v, n);
	if (n == H_FINE_PASSES) {
		if (v[n - 1] - v[0] <= H_AGREE) {
			h_record(true, v[n / 2]); // the median
			return;
		}
		// They disagree: one more pass, then the three closest decide.
		hc.extra = true;
		hc.pass++;
		hc.restarts = 0;
		h_begin_trial(hc.coarse - H_BELOW_FINE, H_STEP_FINE);
		return;
	}
	// Four answers: the tighter of the two runs of three, if it agrees.
	int low = v[2] - v[0], high = v[3] - v[1];
	if (low <= H_AGREE && low <= high) {
		h_record(true, v[1]);
	} else if (high <= H_AGREE) {
		h_record(true, v[2]);
	} else {
		printf("profilewizard: %d Hz answers too scattered; left out\n", h_freq());
		h_record(false, 0); // too scattered to trust: no correction here
	}
}

static void hear_cb(lv_event_t *e) {
	(void)e;
	if (!tonegen_ready()) {
		return;
	}
	unsigned now = tonegen_now_ms();
	tone_slot_t slot;

	if (hc.warmup) {
		// Any audible warm-up beep 80 ms to 1.5 s before the tap: how long it
		// took is this listener's tap delay.
		if (tonegen_slot_for_tap(now, 80, 1500, &slot) && !slot.catch_slot && hc.warm_n < H_WARMUP_TAPS) {
			hc.warm_delay[hc.warm_n++] = (int)(now - slot.onset_ms);
			if (hc.warm_n >= H_WARMUP_TAPS) {
				h_end_warmup();
			}
		}
		return;
	}
	if (hc.mark < 0) {
		return; // the silent gap before a trial
	}
	if (!tonegen_slot_for_tap(now, hc.min_delay, hc.max_delay, &slot) || slot.beep_no <= hc.mark) {
		return; // too soon after a beep, long after one, or from before this trial
	}
	if (slot.catch_slot) {
		// A tap answering silence: a guess. The pass starts over.
		wz.false_taps++;
		h_begin_trial(hc.start, hc.step);
		return;
	}
	// Heard on the very first beep: the trial started too loud to measure
	// anything. Start again 20 dB lower, at most twice.
	if (slot.beep_no - hc.mark == 1 && hc.restarts < 2 && hc.start > H_MIN_LEVEL) {
		hc.restarts++;
		h_begin_trial(hc.start - 200, hc.step);
		return;
	}
	h_pass_done(slot.level);
}

static void skip_tone_cb(lv_event_t *e) {
	(void)e;
	if (hc.warmup) {
		h_end_warmup();
		return;
	}
	h_record(false, 0);
}

// Every 50 ms: start the beeps after the gap, raise the level once per audible
// beep, give up on a pitch not heard even at the ceiling, and start over if
// the volume moved.
static void hearing_tick(void) {
	h_paint_status();
	if (!tonegen_ready()) {
		return;
	}
	if (get_volume_percent() != hc.volume) {
		// Every answer so far was at the old volume and compares with nothing
		// measured at the new one.
		toast_plain("soundprofile_volume_changed");
		h_begin_check();
		return;
	}
	if (hc.warmup) {
		// Twelve beeps with too few taps: carry on with the usual window.
		if (tonegen_beeps() - hc.warm_mark > 12) {
			h_end_warmup();
		}
		return;
	}
	if (hc.mark < 0) {
		if ((int32_t)(lv_tick_get() - hc.wait_until) < 0) {
			return;
		}
		tonegen_set(h_freq(), h_ear(), hc.level, true);
		hc.mark = hc.seen = tonegen_beeps();
		return;
	}
	int b = tonegen_beeps();
	if (b == hc.seen) {
		return;
	}
	hc.seen = b;
	// A beep has just started at hc.level; the next one goes a step louder.
	if (hc.level >= H_MAX_LEVEL) {
		if (++hc.at_max >= H_BEEPS_AT_MAX) {
			h_record(false, 0);
		}
		return;
	}
	hc.level += hc.step;
	if (hc.level > H_MAX_LEVEL) {
		hc.level = H_MAX_LEVEL;
	}
	tonegen_set(h_freq(), h_ear(), hc.level, true);
}

static void build_hearing(void) {
	add_step_header();
	memset(&hc, 0, sizeof(hc));

	// The music is paused for the check: the tones need the output, and quiet.
	wz.music_was_playing = audio_get_status() == AUDIO_STATUS_PLAYING;
	if (wz.music_was_playing) {
		player_key_play_pause();
	}
	wz.false_taps = 0;

	hc.status = add_text("", &font_ui_24, false);
	hc.bar = lv_bar_create(list);
	lv_obj_set_size(hc.bar, lv_pct(100), 10);
	lv_bar_set_range(hc.bar, 0, TUNE_EARS * TUNE_TEST_FREQS);
	lv_obj_set_style_bg_color(hc.bar, theme()->text_secondary, 0);
	lv_obj_set_style_bg_opa(hc.bar, LV_OPA_30, 0);
	lv_obj_set_style_bg_color(hc.bar, theme()->accent, LV_PART_INDICATOR);

	add_text(tr("soundprofile_hearing_tap"), &font_ui_22, true);

	// The big round button: easy to hit without looking.
	lv_obj_t *wrap = lv_obj_create(list);
	lv_obj_remove_style_all(wrap);
	lv_obj_set_size(wrap, lv_pct(100), 240);
	lv_obj_set_scrollable(wrap, false);
	lv_obj_t *big = lv_btn_create(wrap);
	lv_obj_set_size(big, 220, 220);
	lv_obj_center(big);
	lv_obj_set_style_radius(big, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(big, theme()->accent, 0);
	lv_obj_set_style_bg_opa(big, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(big, 0, 0);
	lv_obj_set_style_shadow_width(big, 0, 0);
	lv_obj_add_event_cb(big, hear_cb, LV_EVENT_PRESSED, NULL); // on touch, not release: reaction time matters
	lv_obj_t *l = lv_label_create(big);
	lv_label_set_text(l, tr("soundprofile_i_hear_it"));
	lv_obj_set_style_text_font(l, &font_ui_28, 0);
	lv_obj_set_style_text_color(l, lv_color_white(), 0);
	lv_obj_center(l);

	add_button(list, "soundprofile_skip_tone", false, skip_tone_cb, NULL);

	tonegen_start();
	h_begin_check();
	lv_timer_set_period(timer, H_TICK_MS);
	lv_timer_resume(timer);
}

// ---------------------------------------------------------------------------
// 4. listening choices
//
// Every pair is played at matched loudness: the player's equaliser normally
// turns itself down by its biggest boost, which would make the boosted option
// QUIETER, and a listener comparing the two hears loudness, not tone. So for
// each pair both options share one clip guard, sized to the bigger boost of
// the two, and the louder of the two (by tune_loudness_tenths) is turned down
// by the difference (eq_hold_pregain).
// ---------------------------------------------------------------------------

static void t_result_for(int step, tune_result_t *r) {
	int tastes[TUNE_TASTES];
	memcpy(tastes, wz.tastes, sizeof(tastes));
	tastes[tc.ladder.taste] = step;
	tune_build(&wz.hearing, tastes, (tune_type_t)wz.type, wz.strength, r);
}

// The candidate the selected option stands for, put in place so it is heard.
static void t_apply_selected(void) {
	tune_result_t ra, rb;
	t_result_for(tc.ladder.step_a, &ra);
	t_result_for(tc.ladder.step_b, &rb);
	int la = tune_loudness_tenths(&ra), lb = tune_loudness_tenths(&rb);
	int quieter = la < lb ? la : lb;
	int peak = tune_peak_tenths(&ra) > tune_peak_tenths(&rb) ? tune_peak_tenths(&ra) : tune_peak_tenths(&rb);

	bool b = (tc.selected == 1) != tc.swapped;
	sound_settings_t s;
	soundprofile_compose(&wz.start, b ? &rb : &ra, false, &s);
	soundprofile_apply_settings(&s);
	wz.start_changed = true;
	// The shared guard, and the louder option brought down to the quieter.
	eq_hold_pregain(true, -(peak + T_GUARD_MARGIN) - ((b ? lb : la) - quieter));

	paint_choice(tc.opt[0], tc.selected == 0);
	paint_choice(tc.opt[1], tc.selected == 1);
}

static void option_cb(lv_event_t *e) {
	tc.selected = (int)(intptr_t)lv_event_get_user_data(e);
	t_apply_selected();
}

// Moves to the next choice, or to the review once every one is answered.
static void t_advance(void) {
	if (!tc.ladder.finished) {
		next_round();
		return;
	}
	wz.tastes[tc.ladder.taste] = tc.ladder.result;
	wz.inconsistent += tc.ladder.inconsistent;
	tc.index++;
	if (tc.index >= TUNE_TASTES) {
		go(STEP_REVIEW);
		return;
	}
	tune_ladder_start(&tc.ladder, TASTE_ORDER[tc.index], (tune_type_t)wz.type);
	t_advance();
}

static void keep_cb(lv_event_t *e) {
	(void)e;
	bool b = (tc.selected == 1) != tc.swapped;
	tune_ladder_answer(&tc.ladder, b ? 1 : 0);
	t_advance();
}

static void cant_tell_cb(lv_event_t *e) {
	(void)e;
	tune_ladder_answer(&tc.ladder, -1);
	t_advance();
}

// Vocals, the last and least certain choice, may be skipped outright.
static void skip_question_cb(lv_event_t *e) {
	(void)e;
	tc.ladder.result = 0;
	tc.ladder.finished = true;
	t_advance();
}

static void t_build_round(void) {
	lv_obj_clean(list);
	music_line = NULL;
	add_step_header();

	char text[200];
	snprintf(text, sizeof(text), tr("soundprofile_taste_title"), tr(TASTE_TAG[tc.ladder.taste]), tc.index + 1,
			 TUNE_TASTES);
	add_text(text, &font_ui_24, false);
	const char *note = tc.ladder.taste == TUNE_TASTE_SPACE && wz.type == TUNE_TYPE_SPEAKERS
						   ? "soundprofile_taste_space_speakers_note"
						   : TASTE_NOTE[tc.ladder.taste];
	add_text(tr(note), &font_ui_22, true);

	// Which option is the change is a coin toss each round, so the listener
	// judges what they hear and not which button is "the boost". The repeat
	// that checks an answer always swaps the sides of the question it repeats.
	tc.swapped = tc.ladder.confirming ? !tc.last_swapped : (rand() & 1);
	tc.last_swapped = tc.swapped;
	tc.selected = 0;
	if (tc.ladder.confirming) {
		add_text(tr("soundprofile_taste_again"), &font_ui_20, true);
	}

	lv_obj_t *row = lv_obj_create(list);
	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_column(row, 12, 0);
	for (int i = 0; i < 2; i++) {
		tc.opt[i] = add_button(row, i == 0 ? "soundprofile_option_1" : "soundprofile_option_2", false, option_cb,
							   (void *)(intptr_t)i);
		lv_obj_set_width(tc.opt[i], LV_SIZE_CONTENT);
		lv_obj_set_flex_grow(tc.opt[i], 1);
		lv_obj_set_height(tc.opt[i], 96);
	}
	add_text(tr("soundprofile_taste_how"), &font_ui_20, true);
	add_button(list, "soundprofile_keep_this", true, keep_cb, NULL);
	add_button(list, "soundprofile_cant_tell", false, cant_tell_cb, NULL);
	if (tc.ladder.taste == TUNE_TASTE_VOCALS) {
		add_button(list, "soundprofile_skip_question", false, skip_question_cb, NULL);
	}
	add_music_controls();
	t_apply_selected();
}

static void build_taste(void) {
	// The music comes back for this part if the hearing check paused it.
	if (wz.music_was_playing && audio_get_status() != AUDIO_STATUS_PLAYING) {
		player_key_play_pause();
	}
	wz.music_was_playing = false;
	memset(wz.tastes, 0, sizeof(wz.tastes));
	wz.inconsistent = 0;
	tc.index = 0;
	tune_ladder_start(&tc.ladder, TASTE_ORDER[0], (tune_type_t)wz.type);
	t_build_round();
}

// ---------------------------------------------------------------------------
// 5. review and save
// ---------------------------------------------------------------------------

// The name dialog, as the preset pages have it.
static lv_obj_t *name_layer, *name_field;
static keyboard_t *name_keyboard;

static void name_layer_hide(void) {
	lv_obj_set_hidden(name_layer, true);
	back_btn_hide_on_screen(screen, false);
}

static void name_cancel_cb(lv_event_t *e) {
	(void)e;
	name_layer_hide();
}

static void name_accept_cb(lv_event_t *e) {
	(void)e;
	char name[SOUNDPROFILE_NAME_MAX + 1];
	soundprofile_name_from(lv_textarea_get_text(name_field), name, sizeof(name));
	if (!name[0] || !soundprofile_name_ok(name)) {
		gui_notify_popup(name[0] ? "soundprofile_bad_name" : "name_required");
		return;
	}
	snprintf(wz.name, sizeof(wz.name), "%s", name);
	lv_label_set_text(rv.name_value, wz.name);
	name_layer_hide();
}

static void name_row_cb(lv_event_t *e) {
	(void)e;
	lv_textarea_set_text(name_field, wz.name);
	keyboard_reset(name_keyboard);
	lv_obj_add_state(name_field, LV_STATE_FOCUSED);
	lv_obj_send_event(name_field, LV_EVENT_FOCUSED, NULL);
	lv_obj_set_hidden(name_layer, false);
	lv_obj_move_foreground(name_layer);
	back_btn_hide_on_screen(screen, true);
}

static void build_name_layer(gui_config_t *cfg) {
	name_layer = lv_obj_create(screen);
	lv_obj_set_size(name_layer, cfg->screen_width, cfg->screen_height);
	lv_obj_align(name_layer, LV_ALIGN_TOP_LEFT, 0, 0);
	lv_obj_add_style(name_layer, &theme_style_screen, 0);
	lv_obj_set_style_bg_opa(name_layer, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(name_layer, 0, 0);
	lv_obj_set_style_radius(name_layer, 0, 0);
	lv_obj_set_style_pad_all(name_layer, 0, 0);
	lv_obj_set_scrollable(name_layer, false);
	lv_obj_set_hidden(name_layer, true);

	lv_obj_t *heading = lv_label_create(name_layer);
	lv_label_set_text(heading, tr("soundprofile_name"));
	lv_obj_add_style(heading, &theme_style_text, 0);
	lv_obj_set_style_text_font(heading, &font_ui_24, 0);
	lv_obj_align(heading, LV_ALIGN_TOP_LEFT, cfg->padding, cfg->padding + cfg->top_bar_height + 10);

	lv_obj_t *cancel = lv_btn_create(name_layer);
	lv_obj_set_size(cancel, 56, 56);
	lv_obj_align(cancel, LV_ALIGN_TOP_RIGHT, -cfg->padding, cfg->padding + cfg->top_bar_height);
	lv_obj_set_style_bg_opa(cancel, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(cancel, 0, 0);
	lv_obj_set_style_shadow_width(cancel, 0, 0);
	lv_obj_add_event_cb(cancel, name_cancel_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *x = lv_image_create(cancel);
	lv_image_set_src(x, &icon_close);
	lv_obj_add_style(x, &theme_style_icon, 0);
	lv_obj_center(x);

	name_field = lv_textarea_create(name_layer);
	lv_textarea_set_one_line(name_field, true);
	lv_textarea_set_max_length(name_field, SOUNDPROFILE_NAME_MAX);
	lv_textarea_set_placeholder_text(name_field, tr("name"));
	lv_obj_set_size(name_field, cfg->screen_width - 2 * cfg->padding, 62);
	lv_obj_set_scrollbar_mode(name_field, LV_SCROLLBAR_MODE_OFF);
	lv_obj_align(name_field, LV_ALIGN_TOP_LEFT, cfg->padding, cfg->padding + cfg->top_bar_height + 60);
	lv_obj_add_style(name_field, &theme_style_card, 0);
	lv_obj_set_style_radius(name_field, 12, 0);
	lv_obj_set_style_border_width(name_field, 0, 0);
	lv_obj_set_style_shadow_width(name_field, 0, 0);
	lv_obj_set_style_pad_all(name_field, 14, 0);
	lv_obj_set_style_text_font(name_field, &font_ui_24, 0);
	keyboard_style_caret(name_field);

	name_keyboard = keyboard_create(name_layer, cfg->screen_width, 316, name_field, NULL, "ok", name_accept_cb, NULL);
}

// The result of everything so far, in place and drawn.
static void review_refresh(void) {
	apply_tastes(wz.tastes);
	sound_settings_t now;
	soundprofile_capture(&now);
	profilepage_eq_bars_set(rv.bars, now.eq_tenths);
}

#define STRENGTH_STEPS (TUNE_STRENGTH_MAX / 10 + 1)

static void strength_moved_cb(lv_event_t *e) {
	(void)e;
	wz.strength = (int)lv_slider_get_value(rv.strength_slider) * 10;
	lv_label_set_text_fmt(rv.strength_value, "%d %%", wz.strength);
}

static void strength_released_cb(lv_event_t *e) {
	(void)e;
	review_refresh();
}

static void bind_cb(lv_event_t *e) {
	(void)e;
	wz.bind = lv_obj_has_state(rv.bind_switch, LV_STATE_CHECKED);
}

static void balance_cb(lv_event_t *e) {
	(void)e;
	wz.apply_balance = lv_obj_has_state(rv.balance_switch, LV_STATE_CHECKED);
	review_refresh();
}

static void do_save(void *user) {
	(void)user;
	sound_profile_t p;
	memset(&p, 0, sizeof(p));
	snprintf(p.name, sizeof(p.name), "%s", wz.name);
	p.type = wz.type;
	soundprofile_capture(&p.s); // what is in place is exactly the result
	p.tuned = true;
	p.hearing = wz.hearing;
	memcpy(p.tastes, wz.tastes, sizeof(p.tastes));
	p.strength = wz.strength;
	p.balance_ok = wz.apply_balance;
	if (!soundprofile_save(&p)) {
		toast_error("soundprofile_cannot_save");
		return;
	}
	wz.saved = true;
	soundprofile_activate(p.name);
	if (wz.bind) {
		soundprofile_bind(wz.route.key, wz.route.label, p.name);
	}
	toast_success("soundprofile_saved");
	// Back to the profiles page, which repaints itself with the new one; the
	// unload tidies up the setup.
	switch_screen_return_to(profilepage_screen());
}

static void save_cb(lv_event_t *e) {
	(void)e;
	if (!soundprofile_available()) {
		gui_notify_no_card();
		return;
	}
	if (soundprofile_exists(wz.name) && strcmp(wz.name, wz.again) != 0) {
		confirm_show("soundprofile_overwrite", "soundprofile_overwrite_note", "soundprofile_save", do_save, NULL);
		return;
	}
	do_save(NULL);
}

// "Off", "Light", "Medium" for warmth and space; "Wider" for speakers.
static const char *level_word(tune_taste_t taste, int step) {
	if (step <= 0) {
		return tr("soundprofile_level_off");
	}
	if (taste == TUNE_TASTE_SPACE && wz.type == TUNE_TYPE_SPEAKERS) {
		return tr("soundprofile_level_wider");
	}
	return tr(step == 1 ? "soundprofile_level_light" : "soundprofile_level_medium");
}

static void build_review(void) {
	add_step_header();
	add_text(tr("soundprofile_review_title"), &font_ui_24, false);

	// The last A/B round left whichever option was showing in place, at the
	// held level; the review hears, and saves, exactly what was chosen, at the
	// equaliser's normal level.
	apply_tastes(wz.tastes);
	sound_settings_t now;
	soundprofile_capture(&now);
	rv.bars = profilepage_eq_bars(list, now.eq_tenths);
	add_text(tr("soundprofile_bars_caption"), &font_ui_20, true);

	// What was chosen, in words and decibels.
	char text[400];
	snprintf(text, sizeof(text), tr("soundprofile_review_choices"),
			 wz.tastes[TUNE_TASTE_BASS] * tune_taste_step_tenths(TUNE_TASTE_BASS) / 10,
			 wz.tastes[TUNE_TASTE_TREBLE] * tune_taste_step_tenths(TUNE_TASTE_TREBLE) / 10,
			 wz.tastes[TUNE_TASTE_VOCALS] * tune_taste_step_tenths(TUNE_TASTE_VOCALS) / 10);
	add_text(text, &font_ui_22, true);
	snprintf(text, sizeof(text), tr("soundprofile_review_effects"),
			 level_word(TUNE_TASTE_WARMTH, wz.tastes[TUNE_TASTE_WARMTH]),
			 level_word(TUNE_TASTE_SPACE, wz.tastes[TUNE_TASTE_SPACE]));
	add_text(text, &font_ui_22, true);
	if (wz.inconsistent >= 2) {
		add_text(tr("soundprofile_review_inconsistent"), &font_ui_20, true);
	}

	if (wz.hearing.done) {
		// The correction at full strength, to know whether there is any.
		int curve[10];
		tune_hearing_curve(&wz.hearing, TUNE_STRENGTH_MAX, curve);
		bool any = false;
		for (int b = 0; b < 10; b++) {
			any = any || curve[b] != 0;
		}
		if (any) {
			settingsrow_slider(list, "soundprofile_strength", STRENGTH_STEPS, &rv.strength_value,
							   &rv.strength_slider, strength_moved_cb);
			lv_slider_set_value(rv.strength_slider, wz.strength / 10, LV_ANIM_OFF);
			lv_label_set_text_fmt(rv.strength_value, "%d %%", wz.strength);
			lv_obj_add_event_cb(rv.strength_slider, strength_released_cb, LV_EVENT_RELEASED, NULL);
			add_text(tr("soundprofile_strength_note"), &font_ui_20, true);
		} else {
			add_text(tr("soundprofile_review_no_correction"), &font_ui_20, true);
		}

		// A balance suggestion only when the ears clearly differ, and only
		// applied if the listener turns it on.
		tune_result_t r;
		tune_build(&wz.hearing, wz.tastes, (tune_type_t)wz.type, wz.strength, &r);
		if (r.balance_tenths != 0) {
			static char balance_row[160]; // the row keeps the text it was given
			int b = r.balance_tenths;
			snprintf(balance_row, sizeof(balance_row), tr("soundprofile_balance_suggest"), b < 0 ? 'L' : 'R',
					 abs(b) / 10, abs(b) % 10);
			settingsrow_toggle(list, balance_row, &rv.balance_switch, balance_cb);
			if (wz.apply_balance) {
				lv_obj_add_state(rv.balance_switch, LV_STATE_CHECKED);
			}
		}
		if (wz.false_taps >= 3) {
			add_text(tr("soundprofile_review_guessing"), &font_ui_20, true);
		}
	}
	if (now.peq_on || now.mseb_on) {
		add_text(tr("soundprofile_review_kept"), &font_ui_20, true);
	}

	settingsrow_add(list, "soundprofile_name", &rv.name_value, name_row_cb, NULL);
	lv_label_set_text(rv.name_value, wz.name);

	char bind_text[200], words[SOUNDPROFILE_LABEL_MAX];
	switch (wz.route.kind) {
	case SP_ROUTE_WIRED:
		snprintf(words, sizeof(words), "%s", tr("soundprofile_route_wired"));
		break;
	case SP_ROUTE_LINEOUT:
		snprintf(words, sizeof(words), "%s", tr("soundprofile_route_lineout"));
		break;
	default:
		snprintf(words, sizeof(words), "%s", wz.route.label[0] ? wz.route.label : wz.route.key);
	}
	static char bind_row[200]; // the row keeps the text it was given
	snprintf(bind_text, sizeof(bind_text), tr("soundprofile_bind_to"), words);
	snprintf(bind_row, sizeof(bind_row), "%s", bind_text);
	settingsrow_toggle(list, bind_row, &rv.bind_switch, bind_cb);
	if (wz.bind) {
		lv_obj_add_state(rv.bind_switch, LV_STATE_CHECKED);
	}

	add_button(list, "soundprofile_save", true, save_cb, NULL);
}

// ---------------------------------------------------------------------------
// moving between steps
// ---------------------------------------------------------------------------

static void timer_cb(lv_timer_t *t) {
	(void)t;
	if (!wz.running) {
		return;
	}
	if (wz.step == STEP_HEARING) {
		hearing_tick();
	} else {
		refresh_music_line();
	}
}

static void show_step(step_t step) {
	if (wz.step == STEP_HEARING && step != STEP_HEARING) {
		tonegen_stop();
	}
	// Back before the listening choices: those were only being tried out, so
	// the sound returns to how it was until they are made again.
	if (step != STEP_TASTE) {
		eq_hold_pregain(false, 0); // the A/B's matched level is for the A/B only
	}
	if (step < STEP_TASTE && wz.start_changed) {
		soundprofile_apply_settings(&wz.start);
		wz.start_changed = false;
	}
	wz.step = step;
	lv_obj_clean(list);
	music_line = NULL;
	hc.status = hc.bar = NULL;
	rv.bars = NULL;
	lv_timer_set_period(timer, 500); // the music line's refresh; the check speeds it up
	lv_timer_resume(timer);

	switch (step) {
	case STEP_INTRO:
		build_intro();
		break;
	case STEP_TYPE:
		build_type();
		break;
	case STEP_VOLUME:
		build_volume();
		break;
	case STEP_HEARING_INTRO:
		build_hearing_intro();
		break;
	case STEP_HEARING:
		build_hearing();
		break;
	case STEP_TASTE:
		build_taste();
		break;
	case STEP_REVIEW:
		build_review();
		break;
	}
	lv_obj_scroll_to_y(list, 0, LV_ANIM_OFF);
}

void profilewizard_open(const char *name, int type) {
	if (!soundprofile_available()) {
		gui_notify_no_card();
		return;
	}
	if (wz.running) {
		finish();
	}
	memset(&wz, 0, sizeof(wz));
	srand(lv_tick_get()); // the A/B coin and the start-level jitter
	wz.running = true;
	wz.strength = 100;
	wz.bind = true;
	soundprofile_current_route(&wz.route);
	soundprofile_capture(&wz.start);

	// A first guess at the kind of device: line out feeds an amplifier; the
	// rest are worn until told otherwise.
	if (type >= 0 && type < TUNE_TYPES) {
		wz.type = type;
	} else {
		wz.type = wz.route.kind == SP_ROUTE_LINEOUT ? TUNE_TYPE_SPEAKERS : TUNE_TYPE_HEADPHONES;
	}

	// The name: the profile being set up again, or the device's own name.
	if (name && name[0]) {
		snprintf(wz.name, sizeof(wz.name), "%s", name);
		snprintf(wz.again, sizeof(wz.again), "%s", name);
	} else {
		const char *base = wz.route.kind == SP_ROUTE_WIRED	   ? tr("soundprofile_route_wired")
						   : wz.route.kind == SP_ROUTE_LINEOUT ? tr("soundprofile_route_lineout")
															   : wz.route.label;
		soundprofile_name_from(base, wz.name, sizeof(wz.name));
		if (!wz.name[0]) {
			snprintf(wz.name, sizeof(wz.name), "%s", tr("soundprofile_title"));
		}
	}

	// While the setup runs: no automatic switching under it, and one write of
	// the settings file at the end instead of one per A/B tap.
	soundprofile_pause(true);
	config_hold_saves(true);

	show_step(STEP_INTRO);
	switch_screen(screen);
}

void profilewizard_init(gui_config_t *cfg) {
	config = cfg;
	screen = lv_obj_create(NULL);
	list = settingsrow_page(screen, cfg, "soundprofile_setup_title");
	settingsrow_title_corner_slots(settingsrow_page_title(screen), cfg, 0);
	build_name_layer(cfg);
	switcher_attach_back_gesture(screen);
	switcher_set_back_guard(screen, back_guard);
	switcher_set_back_guard_peek(screen, back_peek);
	lv_obj_add_event_cb(screen, unloaded_cb, LV_EVENT_SCREEN_UNLOADED, NULL);

	timer = lv_timer_create(timer_cb, 500, NULL);
	lv_timer_pause(timer);
}
