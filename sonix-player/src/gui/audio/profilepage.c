#include "profilepage.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/audio/eqpage.h"
#include "src/gui/audio/profilewizard.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/settings/musicsettings.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/system/audio/soundprofile.h"
#include "src/system/core/lang.h"

static gui_config_t *config;

// The three pages: the overview, one profile, and the profile picker an output
// row opens.
static lv_obj_t *main_screen, *main_list;
static lv_obj_t *detail_screen, *detail_list;
static lv_obj_t *picker_screen, *picker_list;

// The profile the detail page shows, and the output the picker is choosing for.
static char detail_name[SOUNDPROFILE_NAME_MAX + 1];
static char picker_key[SOUNDPROFILE_KEY_MAX];
static char picker_label[SOUNDPROFILE_LABEL_MAX];

lv_obj_t *profilepage_screen(void) { return main_screen; }

const char *profilepage_active_text(void) {
	const char *a = soundprofile_active();
	return a[0] ? a : tr("soundprofile_none");
}

// ---------------------------------------------------------------------------
// small building blocks
// ---------------------------------------------------------------------------

// A wrapped line of text across the page.
static lv_obj_t *add_text(lv_obj_t *parent, const char *text, bool dim) {
	lv_obj_t *l = lv_label_create(parent);
	lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(l, lv_pct(100));
	lv_obj_add_style(l, dim ? &theme_style_text_dim : &theme_style_text, 0);
	lv_obj_set_style_text_font(l, dim ? &font_ui_22 : &font_ui_24, 0);
	lv_label_set_text(l, text);
	return l;
}

// An output in words: a device's own name, or the word for the socket.
static void route_words(const sp_route_t *r, char *out, size_t size) {
	switch (r->kind) {
	case SP_ROUTE_WIRED:
		snprintf(out, size, "%s", tr("soundprofile_route_wired"));
		break;
	case SP_ROUTE_LINEOUT:
		snprintf(out, size, "%s", tr("soundprofile_route_lineout"));
		break;
	case SP_ROUTE_OTHER:
		snprintf(out, size, "%s", tr("soundprofile_route_other"));
		break;
	default:
		snprintf(out, size, "%s", r->label[0] ? r->label : r->key);
	}
}

static const lv_image_dsc_t *route_icon(sp_route_kind_t kind) {
	switch (kind) {
	case SP_ROUTE_BLUETOOTH:
		return &icon_bluetooth;
	case SP_ROUTE_USB:
		return &icon_usbaudioout;
	case SP_ROUTE_OTHER:
		return &icon_equalizer;
	default:
		return &icon_headphones;
	}
}

// A card row with an icon, a name and a dim second line, the shape the preset
// lists use. `owned` is freed with the row.
static void row_free_cb(lv_event_t *e) { free(lv_event_get_user_data(e)); }

static lv_obj_t *two_line_row(lv_obj_t *parent, const lv_image_dsc_t *icon, const char *name, const char *sub,
							  bool checked, lv_event_cb_t cb, char *owned) {
	lv_obj_t *row = lv_btn_create(parent);
	lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_min_height(row, 84, 0);
	lv_obj_add_style(row, &theme_style_card, 0);
	lv_obj_add_style(row, &theme_style_card_pressed, LV_STATE_PRESSED);
	lv_obj_set_style_radius(row, 12, 0);
	lv_obj_set_style_border_width(row, 0, 0);
	lv_obj_set_style_shadow_width(row, 0, 0);
	lv_obj_set_style_pad_hor(row, 16, 0);
	lv_obj_set_style_pad_ver(row, 12, 0);
	lv_obj_set_style_pad_column(row, 14, 0);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_event_bubble(row, true);
	if (cb) {
		lv_obj_add_event_cb(row, cb, LV_EVENT_CLICKED, owned);
	}
	if (owned) {
		lv_obj_add_event_cb(row, row_free_cb, LV_EVENT_DELETE, owned);
	}

	lv_obj_t *img = lv_image_create(row);
	lv_image_set_src(img, icon);
	lv_obj_add_style(img, &theme_style_icon, 0);
	lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);

	lv_obj_t *col = lv_obj_create(row);
	lv_obj_remove_style_all(col);
	lv_obj_set_flex_grow(col, 1);
	lv_obj_set_height(col, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(col, 2, 0);
	lv_obj_set_clickable(col, false);

	lv_obj_t *l = lv_label_create(col);
	lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
	lv_obj_set_width(l, lv_pct(100));
	lv_obj_add_style(l, &theme_style_text, 0);
	lv_obj_set_style_text_font(l, &font_ui_24, 0);
	lv_label_set_text(l, name);

	if (sub && sub[0]) {
		lv_obj_t *s = lv_label_create(col);
		lv_label_set_long_mode(s, LV_LABEL_LONG_WRAP);
		lv_obj_set_width(s, lv_pct(100));
		lv_obj_add_style(s, &theme_style_text_dim, 0);
		lv_obj_set_style_text_font(s, &font_ui_20, 0);
		lv_label_set_text(s, sub);
	}

	if (checked) {
		lv_obj_t *tick = lv_image_create(row);
		lv_image_set_src(tick, &icon_check);
		lv_obj_set_style_image_recolor(tick, theme()->accent, 0);
		lv_obj_set_style_image_recolor_opa(tick, LV_OPA_COVER, 0);
	}
	return row;
}

// A pill-shaped button for a short action inside a card.
static lv_obj_t *small_button(lv_obj_t *parent, const char *tag, bool accent, lv_event_cb_t cb) {
	lv_obj_t *b = lv_btn_create(parent);
	lv_obj_set_height(b, 52);
	lv_obj_set_flex_grow(b, 1);
	lv_obj_set_style_radius(b, 26, 0);
	lv_obj_set_style_border_width(b, 0, 0);
	lv_obj_set_style_shadow_width(b, 0, 0);
	if (accent) {
		lv_obj_set_style_bg_color(b, theme()->accent, 0);
		lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
	} else {
		lv_obj_add_style(b, &theme_style_switch, 0);
	}
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *l = lv_label_create(b);
	lv_label_set_text(l, tr(tag));
	lv_obj_set_style_text_font(l, &font_ui_22, 0);
	lv_obj_set_style_text_color(l, accent ? lv_color_white() : theme()->text_primary, 0);
	lv_obj_center(l);
	return b;
}

// ---------------------------------------------------------------------------
// the EQ picture
//
// Ten columns, one per graphic-EQ band. Each has a fixed track with a thin 0 dB
// line across the middle; the bar grows up from that line for a boost and down
// for a cut, to scale with the equaliser's +/-12 dB. Under it, the band's
// frequency. Drawn with plain objects rather than a chart widget so it looks
// like the rest of the interface and costs almost nothing.
// ---------------------------------------------------------------------------

#define BARS_TRACK_H 120
static const char *const BAND_WORD[10] = {"31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"};

lv_obj_t *profilepage_eq_bars(lv_obj_t *parent, const int tenths[10]) {
	lv_obj_t *box = lv_obj_create(parent);
	lv_obj_remove_style_all(box);
	lv_obj_set_size(box, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(box, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_clickable(box, false);
	lv_obj_set_scrollable(box, false);

	for (int b = 0; b < 10; b++) {
		lv_obj_t *col = lv_obj_create(box);
		lv_obj_remove_style_all(col);
		lv_obj_set_size(col, 36, LV_SIZE_CONTENT);
		lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		lv_obj_set_clickable(col, false);

		lv_obj_t *track = lv_obj_create(col);
		lv_obj_remove_style_all(track);
		lv_obj_set_size(track, 36, BARS_TRACK_H);
		lv_obj_set_scrollable(track, false);

		lv_obj_t *zero = lv_obj_create(track);
		lv_obj_remove_style_all(zero);
		lv_obj_set_size(zero, 36, 2);
		lv_obj_set_style_bg_color(zero, theme()->text_secondary, 0);
		lv_obj_set_style_bg_opa(zero, LV_OPA_50, 0);
		lv_obj_align(zero, LV_ALIGN_LEFT_MID, 0, 0);

		lv_obj_t *bar = lv_obj_create(track); // child 1: the bar itself
		lv_obj_remove_style_all(bar);
		lv_obj_set_style_bg_color(bar, theme()->accent, 0);
		lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
		lv_obj_set_style_radius(bar, 4, 0);

		lv_obj_t *word = lv_label_create(col);
		lv_obj_add_style(word, &theme_style_text_dim, 0);
		lv_obj_set_style_text_font(word, &font_ui_14, 0);
		lv_label_set_text(word, BAND_WORD[b]);
	}
	profilepage_eq_bars_set(box, tenths);
	return box;
}

void profilepage_eq_bars_set(lv_obj_t *box, const int tenths[10]) {
	if (!box) {
		return;
	}
	for (int b = 0; b < 10 && b < (int)lv_obj_get_child_count(box); b++) {
		lv_obj_t *track = lv_obj_get_child(lv_obj_get_child(box, b), 0);
		lv_obj_t *bar = lv_obj_get_child(track, 1);
		int v = tenths[b];
		if (v > 120) {
			v = 120;
		} else if (v < -120) {
			v = -120;
		}
		// Half the track is 12 dB; at least 2 px so a small boost still shows.
		int h = abs(v) * (BARS_TRACK_H / 2) / 120;
		if (v != 0 && h < 2) {
			h = 2;
		}
		lv_obj_set_size(bar, 20, h);
		lv_obj_set_hidden(bar, v == 0);
		lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, v > 0 ? BARS_TRACK_H / 2 - h : BARS_TRACK_H / 2);
	}
}

// ---------------------------------------------------------------------------
// the overview page
// ---------------------------------------------------------------------------

static void rebuild_main(void);
static void rebuild_detail(void);
static void open_detail(const char *name);

// The lists are rebuilt from scratch, and often at the press of a button that
// is itself in the list. Deleting a button from inside its own click is not
// safe in LVGL, so those rebuilds run on the next pass of the interface loop.
static void rebuild_main_async(void *user) {
	(void)user;
	if (lv_screen_active() == main_screen) {
		rebuild_main();
	}
}
static void rebuild_detail_async(void *user) {
	(void)user;
	if (lv_screen_active() == detail_screen) {
		rebuild_detail();
	}
}
static void later_main(void) { lv_async_call(rebuild_main_async, NULL); }
static void later_detail(void) { lv_async_call(rebuild_detail_async, NULL); }
static void open_picker(const sp_route_t *route);

static void save_changes_cb(lv_event_t *e) {
	(void)e;
	if (soundprofile_save_active()) {
		toast_success("soundprofile_saved");
	} else {
		toast_error("soundprofile_cannot_save");
	}
	later_main();
}

static void revert_cb(lv_event_t *e) {
	(void)e;
	soundprofile_revert();
	later_main();
}

static lv_obj_t *auto_switch;

static void auto_toggle_cb(lv_event_t *e) {
	(void)e;
	soundprofile_set_auto_enabled(lv_obj_has_state(auto_switch, LV_STATE_CHECKED));
}

static void guided_cb(lv_event_t *e) {
	(void)e;
	profilewizard_open(NULL, -1);
}

// The name dialog behind "Save the current sound".
static lv_obj_t *name_layer, *name_field;
static keyboard_t *name_keyboard;

static void name_layer_hide(void) {
	lv_obj_set_hidden(name_layer, true);
	back_btn_hide_on_screen(main_screen, false);
}

static void name_cancel_cb(lv_event_t *e) {
	(void)e;
	name_layer_hide();
}

static void name_accept_cb(lv_event_t *e) {
	(void)e;
	char name[SOUNDPROFILE_NAME_MAX + 1];
	soundprofile_name_from(lv_textarea_get_text(name_field), name, sizeof(name));
	if (!name[0]) {
		gui_notify_popup("name_required");
		return;
	}
	if (!soundprofile_name_ok(name)) {
		gui_notify_popup("soundprofile_bad_name");
		return;
	}

	sound_profile_t p;
	memset(&p, 0, sizeof(p));
	snprintf(p.name, sizeof(p.name), "%s", name);
	p.type = -1;
	p.strength = 100;
	soundprofile_capture(&p.s);
	if (!soundprofile_save(&p)) {
		toast_error("soundprofile_cannot_save");
		return;
	}
	soundprofile_activate(name);

	// An output with no profile of its own takes the new one, so the next time
	// it is connected the sound comes back the same.
	sp_route_t r;
	soundprofile_current_route(&r);
	if (!soundprofile_binding(r.key)) {
		soundprofile_bind(r.key, r.label, name);
	}
	name_layer_hide();
	toast_success("soundprofile_saved");
	rebuild_main();
}

static void save_current_cb(lv_event_t *e) {
	(void)e;
	if (!soundprofile_available()) {
		gui_notify_no_card();
		return;
	}
	// Suggested: the device's name, which is what most people would call it.
	sp_route_t r;
	soundprofile_current_route(&r);
	char words[SOUNDPROFILE_LABEL_MAX], name[SOUNDPROFILE_NAME_MAX + 1];
	route_words(&r, words, sizeof(words));
	soundprofile_name_from(words, name, sizeof(name));
	lv_textarea_set_text(name_field, name);
	keyboard_reset(name_keyboard);
	lv_obj_add_state(name_field, LV_STATE_FOCUSED);
	lv_obj_send_event(name_field, LV_EVENT_FOCUSED, NULL);
	lv_obj_set_hidden(name_layer, false);
	lv_obj_move_foreground(name_layer);
	back_btn_hide_on_screen(main_screen, true);
}

static void build_name_layer(gui_config_t *cfg) {
	name_layer = lv_obj_create(main_screen);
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

static void profile_row_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	const char *name = lv_event_get_user_data(e);
	if (name) {
		open_detail(name);
	}
}

static bool add_profile_row(const char *name, void *user) {
	(void)user;
	char used[256];
	soundprofile_routes_of(name, tr("soundprofile_route_wired"), tr("soundprofile_route_lineout"),
						   tr("soundprofile_route_other"), used, sizeof(used));
	char sub[300];
	if (used[0]) {
		snprintf(sub, sizeof(sub), tr("soundprofile_used_for"), used);
	} else {
		snprintf(sub, sizeof(sub), "%s", tr("soundprofile_not_assigned"));
	}
	two_line_row(main_list, &icon_equalizer, name, sub, strcmp(name, soundprofile_active()) == 0, profile_row_cb,
				 strdup(name));
	return true;
}

// The outputs list carries a copy of each route for its row.
static void route_row_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	const sp_route_t *r = lv_event_get_user_data(e);
	if (r) {
		open_picker(r);
	}
}

static void add_route_row(const sp_route_t *r, const char *profile, bool now) {
	sp_route_t *copy = malloc(sizeof(*copy));
	if (!copy) {
		return;
	}
	*copy = *r;
	char words[SOUNDPROFILE_LABEL_MAX + 32];
	route_words(r, words, sizeof(words));
	if (now) {
		size_t n = strlen(words);
		snprintf(words + n, sizeof(words) - n, "  \xE2\x80\xA2 %s", tr("soundprofile_now"));
	}
	two_line_row(main_list, route_icon(r->kind), words, profile ? profile : tr("soundprofile_none"), false,
				 route_row_cb, (char *)copy);
}

typedef struct {
	const char *now_key;
	bool other_seen;
} route_walk_t;

static bool add_known_route(const sp_route_t *r, const char *profile, void *user) {
	route_walk_t *w = user;
	if (strcmp(r->key, w->now_key) == 0) {
		return true; // listed first, already
	}
	if (r->kind == SP_ROUTE_OTHER) {
		w->other_seen = true;
		return true; // listed last, always
	}
	add_route_row(r, profile, false);
	return true;
}

static void rebuild_main(void) {
	lv_obj_clean(main_list);

	if (!soundprofile_available()) {
		add_text(main_list, tr("soundprofile_no_card"), true);
		return;
	}

	sp_route_t now;
	soundprofile_current_route(&now);
	char words[SOUNDPROFILE_LABEL_MAX];
	route_words(&now, words, sizeof(words));

	// The status card: where the sound goes, which profile is in use, and
	// whether it has been changed since it was saved.
	lv_obj_t *card = lv_obj_create(main_list);
	lv_obj_set_size(card, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_add_style(card, &theme_style_card, 0);
	lv_obj_set_style_radius(card, 12, 0);
	lv_obj_set_style_border_width(card, 0, 0);
	lv_obj_set_style_shadow_width(card, 0, 0);
	lv_obj_set_style_pad_all(card, 16, 0);
	lv_obj_set_style_pad_row(card, 8, 0);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_scrollable(card, false);
	lv_obj_set_event_bubble(card, true);

	char line[256];
	snprintf(line, sizeof(line), tr("soundprofile_playing_through"), words);
	add_text(card, line, true);
	const char *active = soundprofile_active();
	snprintf(line, sizeof(line), tr("soundprofile_in_use"), active[0] ? active : tr("soundprofile_none"));
	add_text(card, line, false);

	if (soundprofile_modified()) {
		add_text(card, tr("soundprofile_changed_note"), true);
		lv_obj_t *buttons = lv_obj_create(card);
		lv_obj_remove_style_all(buttons);
		lv_obj_set_size(buttons, lv_pct(100), LV_SIZE_CONTENT);
		lv_obj_set_flex_flow(buttons, LV_FLEX_FLOW_ROW);
		lv_obj_set_style_pad_column(buttons, 12, 0);
		small_button(buttons, "soundprofile_save_changes", true, save_changes_cb);
		small_button(buttons, "soundprofile_revert", false, revert_cb);
	}

	settingsrow_toggle(main_list, "soundprofile_auto", &auto_switch, auto_toggle_cb);
	if (soundprofile_auto_enabled()) {
		lv_obj_add_state(auto_switch, LV_STATE_CHECKED);
	}

	settingsrow_action(main_list, "soundprofile_new_guided", guided_cb, NULL);
	settingsrow_action(main_list, "soundprofile_save_current", save_current_cb, NULL);

	settingsrow_heading(main_list, "soundprofile_profiles");
	if (soundprofile_for_each(add_profile_row, NULL) == 0) {
		add_text(main_list, tr("soundprofile_no_profiles"), true);
	}

	// Every output: the one in use first, then every other the player knows,
	// then the fallback for all the rest.
	settingsrow_heading(main_list, "soundprofile_outputs");
	add_route_row(&now, soundprofile_binding(now.key), true);
	route_walk_t walk = {now.key, false};
	soundprofile_for_each_route(add_known_route, &walk);
	if (strcmp(now.key, SP_ROUTE_OTHER_KEY) != 0) {
		sp_route_t other = {SP_ROUTE_OTHER_KEY, "", SP_ROUTE_OTHER};
		add_route_row(&other, soundprofile_binding(SP_ROUTE_OTHER_KEY), false);
	}
	add_text(main_list, tr("soundprofile_outputs_note"), true);
}

static void main_loaded_cb(lv_event_t *e) {
	(void)e;
	rebuild_main();
}

// ---------------------------------------------------------------------------
// one profile
// ---------------------------------------------------------------------------

static sound_profile_t detail;
static lv_obj_t *detail_bars, *strength_value, *strength_slider;

static void use_now_cb(lv_event_t *e) {
	(void)e;
	if (soundprofile_activate(detail_name)) {
		toast_success("soundprofile_applied");
	}
	later_detail();
}

static void assign_here_cb(lv_event_t *e) {
	(void)e;
	sp_route_t r;
	soundprofile_current_route(&r);
	soundprofile_bind(r.key, r.label, detail_name);
	// Assigned to what is playing now: it should also be what is heard now.
	if (soundprofile_auto_enabled()) {
		soundprofile_activate(detail_name);
	}
	toast_success("soundprofile_assigned");
	later_detail();
}

static void do_overwrite(void *user) {
	(void)user;
	soundprofile_capture(&detail.s);
	if (soundprofile_save(&detail)) {
		toast_success("soundprofile_saved");
	} else {
		toast_error("soundprofile_cannot_save");
	}
	later_detail();
}

static void overwrite_cb(lv_event_t *e) {
	(void)e;
	confirm_show("soundprofile_overwrite", "soundprofile_overwrite_note", "soundprofile_save", do_overwrite, NULL);
}

static void retune_cb(lv_event_t *e) {
	(void)e;
	profilewizard_open(detail_name, detail.type);
}

static void do_delete(void *user) {
	(void)user;
	soundprofile_delete(detail_name);
	back_btn_cb(NULL);
}

static void delete_cb(lv_event_t *e) {
	(void)e;
	char msg[200];
	snprintf(msg, sizeof(msg), tr("soundprofile_delete_note"), detail_name);
	confirm_show("soundprofile_delete", msg, "delete", do_delete, NULL);
}

// The hearing correction's strength, for a profile the setup made: the curve is
// rebuilt from what the setup learned, so it can be softened or firmed up later
// without doing the check again.
static int strength_from_slider(void) { return (int)lv_slider_get_value(strength_slider) * 10; }
#define STRENGTH_STEPS (TUNE_STRENGTH_MAX / 10 + 1)

static void strength_moved_cb(lv_event_t *e) {
	(void)e;
	lv_label_set_text_fmt(strength_value, "%d %%", strength_from_slider());
}

static void strength_released_cb(lv_event_t *e) {
	(void)e;
	detail.strength = strength_from_slider();
	tune_result_t r;
	int type = detail.type >= 0 ? detail.type : TUNE_TYPE_HEADPHONES;
	tune_build(&detail.hearing, detail.tastes, (tune_type_t)type, detail.strength, &r);
	sound_settings_t s;
	soundprofile_compose(&detail.s, &r, detail.balance_ok, &s);
	detail.s = s;
	soundprofile_save(&detail);
	if (strcmp(detail_name, soundprofile_active()) == 0) {
		soundprofile_apply_settings(&detail.s);
	}
	profilepage_eq_bars_set(detail_bars, detail.s.eq_tenths);
}

// "Equaliser on, Crossfeed 45 %, ..." -- what the profile turns on, in words.
static void summary_text(const sound_settings_t *s, char *out, size_t size) {
	size_t n = 0;
#define ADD(...)                                                        \
	do {                                                                \
		if (n < size) {                                                 \
			int w = snprintf(out + n, size - n, __VA_ARGS__);           \
			n += w > 0 ? (size_t)w : 0;                                 \
		}                                                               \
	} while (0)
	ADD("%s: %s\n", tr("equaliser"), tr(s->eq_on ? "soundprofile_on" : "soundprofile_off"));
	ADD("%s: %s\n", tr("peq"), tr(s->peq_on ? "soundprofile_on" : "soundprofile_off"));
	ADD("%s: %s\n", tr("mseb"), tr(s->mseb_on ? "soundprofile_on" : "soundprofile_off"));
	if (s->crossfeed_on) {
		ADD("%s: %d %%\n", tr("musicsettings_crossfeed"), s->crossfeed_level);
	}
	if (s->soundfield_on) {
		ADD("%s: %d.%02d\n", tr("musicsettings_soundfield"), s->soundfield_width / 100, s->soundfield_width % 100);
	}
	if (s->balance_on && s->balance) {
		ADD("%s: %c %d.%d dB\n", tr("musicsettings_balance_mono"), s->balance < 0 ? 'L' : 'R', abs(s->balance) / 10,
			abs(s->balance) % 10);
	}
	if (s->harmonic_on) {
		ADD("%s: %d\n", tr("musicsettings_harmonic"), s->harmonic_level);
	}
	if (s->mono_on) {
		ADD("%s\n", tr("soundprofile_mono"));
	}
#undef ADD
	if (n > 0 && n <= size && out[n - 1] == '\n') {
		out[n - 1] = '\0';
	}
}

static void rebuild_detail(void) {
	lv_obj_clean(detail_list);
	detail_bars = NULL;
	if (!soundprofile_load(detail_name, &detail)) {
		add_text(detail_list, tr("soundprofile_cannot_load"), true);
		return;
	}

	char used[256], line[320];
	soundprofile_routes_of(detail_name, tr("soundprofile_route_wired"), tr("soundprofile_route_lineout"),
						   tr("soundprofile_route_other"), used, sizeof(used));
	if (used[0]) {
		snprintf(line, sizeof(line), tr("soundprofile_used_for"), used);
	} else {
		snprintf(line, sizeof(line), "%s", tr("soundprofile_not_assigned"));
	}
	add_text(detail_list, line, true);
	if (strcmp(detail_name, soundprofile_active()) == 0) {
		add_text(detail_list, tr(soundprofile_modified() ? "soundprofile_in_use_changed" : "soundprofile_in_use_now"),
				 false);
	}

	detail_bars = profilepage_eq_bars(detail_list, detail.s.eq_tenths);
	add_text(detail_list, tr("soundprofile_bars_caption"), true);

	char summary[600];
	summary_text(&detail.s, summary, sizeof(summary));
	add_text(detail_list, summary, false);

	settingsrow_action(detail_list, "soundprofile_use_now", use_now_cb, NULL);

	sp_route_t r;
	soundprofile_current_route(&r);
	char words[SOUNDPROFILE_LABEL_MAX];
	route_words(&r, words, sizeof(words));
	static char assign_text[200]; // rows keep the pointer to their name
	snprintf(assign_text, sizeof(assign_text), tr("soundprofile_assign_to"), words);
	if (!soundprofile_binding(r.key) || strcmp(soundprofile_binding(r.key), detail_name) != 0) {
		settingsrow_action(detail_list, assign_text, assign_here_cb, NULL);
	}

	if (detail.tuned && detail.hearing.done) {
		settingsrow_slider(detail_list, "soundprofile_strength", STRENGTH_STEPS, &strength_value, &strength_slider,
						   strength_moved_cb);
		lv_slider_set_value(strength_slider, detail.strength / 10, LV_ANIM_OFF);
		lv_label_set_text_fmt(strength_value, "%d %%", detail.strength);
		lv_obj_add_event_cb(strength_slider, strength_released_cb, LV_EVENT_RELEASED, NULL);
		add_text(detail_list, tr("soundprofile_strength_note"), true);
	}

	settingsrow_action(detail_list, "soundprofile_overwrite", overwrite_cb, NULL);
	settingsrow_action(detail_list, "soundprofile_retune", retune_cb, NULL);
	settingsrow_action(detail_list, "soundprofile_delete", delete_cb, NULL);
}

static void open_detail(const char *name) {
	snprintf(detail_name, sizeof(detail_name), "%s", name);
	lv_label_set_text(settingsrow_page_title(detail_screen), detail_name);
	rebuild_detail();
	switch_screen(detail_screen);
}

// ---------------------------------------------------------------------------
// the picker: which profile an output uses
// ---------------------------------------------------------------------------

static void rebuild_picker(void);

static void pick_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	const char *name = lv_event_get_user_data(e); // NULL is "no profile"
	soundprofile_bind(picker_key, picker_label, name);

	// Chosen for the output in use: heard at once.
	sp_route_t now;
	soundprofile_current_route(&now);
	if (name && strcmp(now.key, picker_key) == 0 && soundprofile_auto_enabled()) {
		soundprofile_activate(name);
	}
	back_btn_cb(NULL);
}

static bool add_pick_row(const char *name, void *user) {
	(void)user;
	const char *current = soundprofile_binding(picker_key);
	two_line_row(picker_list, &icon_equalizer, name, NULL, current && strcmp(current, name) == 0, pick_cb,
				 strdup(name));
	return true;
}

static void rebuild_picker(void) {
	lv_obj_clean(picker_list);
	two_line_row(picker_list, &icon_close, tr("soundprofile_none"), tr("soundprofile_none_note"),
				 soundprofile_binding(picker_key) == NULL, pick_cb, NULL);
	soundprofile_for_each(add_pick_row, NULL);
}

static void open_picker(const sp_route_t *route) {
	snprintf(picker_key, sizeof(picker_key), "%s", route->key);
	snprintf(picker_label, sizeof(picker_label), "%s", route->label);
	char words[SOUNDPROFILE_LABEL_MAX];
	route_words(route, words, sizeof(words));
	lv_label_set_text(settingsrow_page_title(picker_screen), words);
	rebuild_picker();
	switch_screen(picker_screen);
}

// ---------------------------------------------------------------------------
// what the profile engine reports
// ---------------------------------------------------------------------------

static sp_route_t offered_route;

static void set_up_offered(void *user) {
	(void)user;
	profilewizard_open(NULL, -1);
}

static void engine_notice(sp_event_t ev, const char *profile, const sp_route_t *route) {
	switch (ev) {
	case SP_EVENT_APPLIED:
		// The settings changed under every sound page: repaint them, and this
		// page if it is the one on screen.
		musicsettings_refresh_sound();
		later_main();
		break;
	case SP_EVENT_SWITCHED: {
		static char text[160]; // the toast keeps the pointer for a moment
		snprintf(text, sizeof(text), tr("soundprofile_switched"), profile);
		toast_plain(text);
		break;
	}
	case SP_EVENT_NEW_OUTPUT: {
		if (profilewizard_running() || !route) {
			break;
		}
		offered_route = *route;
		static char title[200];
		char words[SOUNDPROFILE_LABEL_MAX];
		route_words(route, words, sizeof(words));
		snprintf(title, sizeof(title), tr("soundprofile_new_output"), words);
		confirm_show(title, "soundprofile_new_output_note", "soundprofile_set_up", set_up_offered, NULL);
		break;
	}
	}
}

// ---------------------------------------------------------------------------
// construction
// ---------------------------------------------------------------------------

void profilepage_init(gui_config_t *cfg) {
	config = cfg;

	main_screen = lv_obj_create(NULL);
	main_list = settingsrow_page(main_screen, cfg, "soundprofile_title");
	settingsrow_title_corner_slots(settingsrow_page_title(main_screen), cfg, 0);
	build_name_layer(cfg);
	lv_obj_add_event_cb(main_screen, main_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	switcher_attach_back_gesture(main_screen);

	detail_screen = lv_obj_create(NULL);
	detail_list = settingsrow_page(detail_screen, cfg, "soundprofile_title");
	settingsrow_title_corner_slots(settingsrow_page_title(detail_screen), cfg, 0);
	switcher_attach_back_gesture(detail_screen);

	picker_screen = lv_obj_create(NULL);
	picker_list = settingsrow_page(picker_screen, cfg, "soundprofile_title");
	settingsrow_title_corner_slots(settingsrow_page_title(picker_screen), cfg, 0);
	switcher_attach_back_gesture(picker_screen);

	profilewizard_init(cfg);
	soundprofile_set_notify(engine_notice);
}
