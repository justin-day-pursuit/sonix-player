#include "soundprofile.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "src/system/audio/alsa-controls.h"
#include "src/system/audio/audio.h"
#include "src/system/audio/harmonic.h"
#include "src/system/audio/usbaudio.h"
#include "src/system/bluetooth/bluetooth.h"
#include "src/system/core/config.h"

// <card>/.local/profiles, or empty while there is no card.
static char dir[400];

// The profile in use, and its file's contents as last read or written: what
// "modified" compares the live settings against.
static char active[SOUNDPROFILE_NAME_MAX + 1];
static sound_profile_t active_saved;
static bool active_saved_ok;

static soundprofile_notify_cb_t notify_cb;
static bool paused;

static void notify(sp_event_t ev, const char *profile, const sp_route_t *route) {
	if (notify_cb) {
		notify_cb(ev, profile, route);
	}
}

void soundprofile_set_notify(soundprofile_notify_cb_t cb) { notify_cb = cb; }
void soundprofile_pause(bool p) { paused = p; }

// ===========================================================================
// The output assignments (routes.ini)
//
// A small table held in memory and written back whole on every change: it is
// a handful of lines, and changes happen only when somebody assigns a profile
// or a new device turns up.
// ===========================================================================

#define MAX_ROUTES 48

typedef struct {
	char key[SOUNDPROFILE_KEY_MAX];
	char label[SOUNDPROFILE_LABEL_MAX];
	char profile[SOUNDPROFILE_NAME_MAX + 1]; // "" = no profile, only remembered
} route_entry_t;

static route_entry_t routes[MAX_ROUTES];
static int route_count;

static sp_route_kind_t kind_of_key(const char *key) {
	if (strcmp(key, "wired") == 0) {
		return SP_ROUTE_WIRED;
	}
	if (strcmp(key, "lineout") == 0) {
		return SP_ROUTE_LINEOUT;
	}
	if (strncmp(key, "bt_", 3) == 0) {
		return SP_ROUTE_BLUETOOTH;
	}
	if (strncmp(key, "usb_", 4) == 0) {
		return SP_ROUTE_USB;
	}
	return SP_ROUTE_OTHER;
}

static route_entry_t *route_find(const char *key) {
	for (int i = 0; i < route_count; i++) {
		if (strcmp(routes[i].key, key) == 0) {
			return &routes[i];
		}
	}
	return NULL;
}

static route_entry_t *route_get(const char *key) {
	route_entry_t *r = route_find(key);
	if (r || route_count >= MAX_ROUTES) {
		return r;
	}
	r = &routes[route_count++];
	memset(r, 0, sizeof(*r));
	snprintf(r->key, sizeof(r->key), "%s", key);
	return r;
}

static void trim(char *s) {
	char *start = s;
	while (*start == ' ' || *start == '\t') {
		start++;
	}
	if (start != s) {
		memmove(s, start, strlen(start) + 1);
	}
	size_t n = strlen(s);
	while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
		s[--n] = '\0';
	}
}

// Creates <card>/.local and <card>/.local/profiles as needed.
static bool ensure_dir(void) {
	if (!dir[0]) {
		return false;
	}
	char parent[sizeof(dir)];
	snprintf(parent, sizeof(parent), "%s", dir);
	char *slash = strrchr(parent, '/');
	if (slash) {
		*slash = '\0';
		mkdir(parent, 0755);
	}
	if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
		fprintf(stderr, "soundprofile: cannot create %s: %s\n", dir, strerror(errno));
		return false;
	}
	return true;
}

// Writes `path` by way of a temporary file and a rename, so a power cut leaves
// the old file or the new one, never half of one.
static FILE *open_atomic(const char *path, char *temp, size_t temp_size) {
	snprintf(temp, temp_size, "%s.tmp", path);
	return fopen(temp, "w");
}

static bool close_atomic(FILE *f, const char *temp, const char *path) {
	bool ok = fflush(f) == 0;
	ok = (fclose(f) == 0) && ok;
	if (!ok || rename(temp, path) != 0) {
		unlink(temp);
		fprintf(stderr, "soundprofile: could not write %s\n", path);
		return false;
	}
	return true;
}

static void routes_load(void) {
	route_count = 0;
	if (!dir[0]) {
		return;
	}
	char path[512];
	snprintf(path, sizeof(path), "%s/routes.ini", dir);
	FILE *f = fopen(path, "r");
	if (!f) {
		return; // none yet
	}
	char line[512], section[32] = "";
	while (fgets(line, sizeof(line), f)) {
		trim(line);
		if (!line[0] || line[0] == '#' || line[0] == ';') {
			continue;
		}
		if (line[0] == '[') {
			snprintf(section, sizeof(section), "%s", line);
			continue;
		}
		char *eq = strchr(line, '=');
		if (!eq) {
			continue;
		}
		*eq = '\0';
		char key[128], value[400];
		snprintf(key, sizeof(key), "%s", line);
		snprintf(value, sizeof(value), "%s", eq + 1);
		trim(key);
		trim(value);
		route_entry_t *r = route_get(key);
		if (!r) {
			continue;
		}
		if (strcmp(section, "[profile]") == 0) {
			snprintf(r->profile, sizeof(r->profile), "%s", value);
		} else if (strcmp(section, "[label]") == 0) {
			snprintf(r->label, sizeof(r->label), "%s", value);
		}
	}
	fclose(f);
}

static void routes_save(void) {
	if (!ensure_dir()) {
		return;
	}
	char path[512], temp[520];
	snprintf(path, sizeof(path), "%s/routes.ini", dir);
	FILE *f = open_atomic(path, temp, sizeof(temp));
	if (!f) {
		return;
	}
	fprintf(f, "# Which sound profile each output uses. Written by the player; hand edits are read back.\n");
	fprintf(f, "# wired = headphone socket, lineout = line out, bt_<address> = a Bluetooth device,\n");
	fprintf(f, "# usb_<name> = a USB DAC, other = any output with no profile of its own.\n\n[profile]\n");
	for (int i = 0; i < route_count; i++) {
		if (routes[i].profile[0]) {
			fprintf(f, "%s = %s\n", routes[i].key, routes[i].profile);
		}
	}
	fprintf(f, "\n[label]\n");
	for (int i = 0; i < route_count; i++) {
		if (routes[i].label[0]) {
			fprintf(f, "%s = %s\n", routes[i].key, routes[i].label);
		}
	}
	close_atomic(f, temp, path);
}

const char *soundprofile_binding(const char *route_key) {
	route_entry_t *r = route_find(route_key);
	return r && r->profile[0] ? r->profile : NULL;
}

void soundprofile_bind(const char *route_key, const char *label, const char *profile) {
	route_entry_t *r = route_get(route_key);
	if (!r) {
		return;
	}
	snprintf(r->profile, sizeof(r->profile), "%s", profile ? profile : "");
	if (label && label[0]) {
		snprintf(r->label, sizeof(r->label), "%s", label);
	}
	routes_save();
}

int soundprofile_for_each_route(soundprofile_route_cb_t cb, void *user) {
	int n = 0;
	for (int i = 0; i < route_count; i++) {
		sp_route_t r;
		snprintf(r.key, sizeof(r.key), "%s", routes[i].key);
		snprintf(r.label, sizeof(r.label), "%s", routes[i].label);
		r.kind = kind_of_key(routes[i].key);
		n++;
		if (!cb(&r, routes[i].profile[0] ? routes[i].profile : NULL, user)) {
			break;
		}
	}
	return n;
}

void soundprofile_routes_of(const char *profile, const char *wired_word, const char *lineout_word,
							const char *other_word, char *out, int out_size) {
	out[0] = '\0';
	int used = 0;
	for (int i = 0; i < route_count; i++) {
		if (strcmp(routes[i].profile, profile) != 0) {
			continue;
		}
		const char *text;
		switch (kind_of_key(routes[i].key)) {
		case SP_ROUTE_WIRED:
			text = wired_word;
			break;
		case SP_ROUTE_LINEOUT:
			text = lineout_word;
			break;
		case SP_ROUTE_OTHER:
			text = other_word;
			break;
		default:
			text = routes[i].label[0] ? routes[i].label : routes[i].key;
		}
		int w = snprintf(out + used, (size_t)(out_size - used), "%s%s", used ? ", " : "", text);
		if (w < 0 || used + w >= out_size) {
			break;
		}
		used += w;
	}
}

// ===========================================================================
// The settings
// ===========================================================================

void soundprofile_capture(sound_settings_t *s) {
	memset(s, 0, sizeof(*s));
	s->eq_on = eq_get_enabled();
	s->eq_width = eq_get_width();
	for (int b = 0; b < EQ_BANDS; b++) {
		s->eq_tenths[b] = eq_get_band_tenths(b);
	}
	s->peq_on = peq_get_enabled();
	s->peq_preamp = peq_get_preamp();
	for (int b = 0; b < PEQ_BANDS; b++) {
		peq_get_band(b, &s->peq[b]);
	}
	s->mseb_on = mseb_get_enabled();
	s->mseb_range = mseb_get_range();
	for (int b = 0; b < MSEB_BANDS; b++) {
		s->mseb[b] = mseb_get_value(b);
	}
	s->soundfield_on = soundfield_get_enabled();
	s->soundfield_width = soundfield_get_width();
	s->crossfeed_on = crossfeed_get_enabled();
	s->crossfeed_level = crossfeed_get_level();
	s->crossfeed_cutoff = crossfeed_get_cutoff();
	s->crossfeed_delay = crossfeed_get_delay();
	s->mono_on = mono_get_enabled();
	s->balance_on = balance_get_enabled();
	s->balance = balance_get_value();
	s->harmonic_on = harmonic_get_enabled();
	s->harmonic_level = harmonic_get_level();
	s->dac_filter = (int)config_get_int("audio", "dac_filter", 0);
}

void soundprofile_apply_settings(const sound_settings_t *s) {
	// Every setter below saves on its own; held, the file is written once.
	config_hold_saves(true);

	eq_set_width(s->eq_width);
	for (int b = 0; b < EQ_BANDS; b++) {
		eq_set_band_tenths(b, s->eq_tenths[b]);
	}
	eq_save();
	eq_set_enabled(s->eq_on);

	for (int b = 0; b < PEQ_BANDS; b++) {
		peq_set_band(b, &s->peq[b]);
	}
	peq_set_preamp(s->peq_preamp);
	peq_set_enabled(s->peq_on);

	// The range first: it clamps the values, and a value set before a wider
	// range would be clipped to the narrow one.
	mseb_set_range(s->mseb_range);
	for (int b = 0; b < MSEB_BANDS; b++) {
		mseb_set_value(b, s->mseb[b]);
	}
	mseb_save();
	mseb_set_enabled(s->mseb_on);

	soundfield_set_width(s->soundfield_width);
	soundfield_set_enabled(s->soundfield_on);

	crossfeed_set_level(s->crossfeed_level);
	crossfeed_set_cutoff(s->crossfeed_cutoff);
	crossfeed_set_delay(s->crossfeed_delay);
	crossfeed_set_enabled(s->crossfeed_on);

	mono_set_enabled(s->mono_on);

	balance_set_value(s->balance);
	balance_set_enabled(s->balance_on);

	harmonic_set_level(s->harmonic_level);
	harmonic_set_enabled(s->harmonic_on);

	config_set_int("audio", "dac_filter", s->dac_filter);
	set_dac_filter(s->dac_filter);

	config_hold_saves(false);
	notify(SP_EVENT_APPLIED, NULL, NULL);
}

bool soundprofile_settings_equal(const sound_settings_t *a, const sound_settings_t *b) {
	if (a->eq_on != b->eq_on || a->eq_width != b->eq_width || a->peq_on != b->peq_on ||
		a->peq_preamp != b->peq_preamp || a->mseb_on != b->mseb_on || a->mseb_range != b->mseb_range ||
		a->soundfield_on != b->soundfield_on || a->soundfield_width != b->soundfield_width ||
		a->crossfeed_on != b->crossfeed_on || a->crossfeed_level != b->crossfeed_level ||
		a->crossfeed_cutoff != b->crossfeed_cutoff || a->crossfeed_delay != b->crossfeed_delay ||
		a->mono_on != b->mono_on || a->balance_on != b->balance_on || a->balance != b->balance ||
		a->harmonic_on != b->harmonic_on || a->harmonic_level != b->harmonic_level ||
		a->dac_filter != b->dac_filter) {
		return false;
	}
	for (int i = 0; i < EQ_BANDS; i++) {
		if (a->eq_tenths[i] != b->eq_tenths[i]) {
			return false;
		}
	}
	for (int i = 0; i < MSEB_BANDS; i++) {
		if (a->mseb[i] != b->mseb[i]) {
			return false;
		}
	}
	for (int i = 0; i < PEQ_BANDS; i++) {
		const peq_band_t *x = &a->peq[i], *y = &b->peq[i];
		if (x->on != y->on || x->type != y->type || x->freq != y->freq || x->gain_tenths != y->gain_tenths ||
			x->q_cent != y->q_cent) {
			return false;
		}
	}
	return true;
}

void soundprofile_compose(const sound_settings_t *base, const tune_result_t *r, bool apply_balance,
						  sound_settings_t *out) {
	*out = *base;
	bool any = false;
	for (int b = 0; b < EQ_BANDS; b++) {
		out->eq_tenths[b] = r->geq_tenths[b];
		any = any || r->geq_tenths[b] != 0;
	}
	out->eq_on = any; // a flat curve needs no equaliser running

	if (apply_balance) {
		out->balance_on = r->balance_tenths != 0;
		out->balance = r->balance_tenths;
	}

	out->crossfeed_on = r->crossfeed_level > 0;
	if (r->crossfeed_level > 0) {
		out->crossfeed_level = r->crossfeed_level;
		out->crossfeed_cutoff = r->crossfeed_cutoff;
	}

	out->soundfield_on = r->soundfield_width != SOUNDFIELD_WIDTH_DEFAULT;
	out->soundfield_width = r->soundfield_width;
}

// ===========================================================================
// Profile files
//
// Plain text, a section per effect, so a profile can be read, copied to
// another player, or fixed by hand:
//
//     [profile]
//     type = headphones
//     [eq]
//     enabled = 1
//     width = 1
//     bands = 0,0,15,30,0,0,20,10,25,15
//     ...
// ===========================================================================

static const char *const TYPE_WORD[TUNE_TYPES] = {"earbuds", "headphones", "speakers"};

bool soundprofile_name_ok(const char *name) {
	if (!name || !name[0] || strlen(name) > SOUNDPROFILE_NAME_MAX) {
		return false;
	}
	for (const char *c = name; *c; c++) {
		if (strchr("/\\:*?\"<>|", *c) || (unsigned char)*c < 32) {
			return false;
		}
	}
	// "routes" is the assignments file's own name.
	return strcmp(name, "routes") != 0 && name[0] != '.';
}

void soundprofile_name_from(const char *text, char *out, int out_size) {
	snprintf(out, (size_t)out_size, "%s", text ? text : "");
	for (char *c = out; *c; c++) {
		if (strchr("/\\:*?\"<>|", *c) || (unsigned char)*c < 32) {
			*c = ' ';
		}
	}
	trim(out);
	if (out[0] == '.') {
		out[0] = ' ';
		trim(out);
	}
	if ((int)strlen(out) > SOUNDPROFILE_NAME_MAX) {
		out[SOUNDPROFILE_NAME_MAX] = '\0';
	}
}

static bool profile_path(const char *name, char *out, size_t size) {
	if (!dir[0] || !soundprofile_name_ok(name)) {
		return false;
	}
	return (size_t)snprintf(out, size, "%s/%s.profile", dir, name) < size;
}

bool soundprofile_exists(const char *name) {
	char path[512];
	struct stat st;
	return profile_path(name, path, sizeof(path)) && stat(path, &st) == 0;
}

// "1,2,3" into up to `max` integers; returns how many were read.
static int parse_list(const char *text, int *out, int max) {
	int n = 0;
	const char *p = text;
	while (*p && n < max) {
		char *end;
		long v = strtol(p, &end, 10);
		if (end == p) {
			break;
		}
		out[n++] = (int)v;
		p = end;
		while (*p == ',' || *p == ' ') {
			p++;
		}
	}
	return n;
}

static void write_list(FILE *f, const char *key, const int *v, int n) {
	fprintf(f, "%s = ", key);
	for (int i = 0; i < n; i++) {
		fprintf(f, i ? ",%d" : "%d", v[i]);
	}
	fputc('\n', f);
}

// The hearing check's thresholds, "x" where a pitch has no answer.
static void write_hearing(FILE *f, const char *key, const tune_hearing_t *h, int ear) {
	fprintf(f, "%s = ", key);
	for (int i = 0; i < TUNE_TEST_FREQS; i++) {
		if (i) {
			fputc(',', f);
		}
		if (h->valid[ear][i]) {
			fprintf(f, "%d", h->threshold_tenths[ear][i]);
		} else {
			fputc('x', f);
		}
	}
	fputc('\n', f);
}

static void parse_hearing(const char *text, tune_hearing_t *h, int ear) {
	const char *p = text;
	for (int i = 0; i < TUNE_TEST_FREQS && *p; i++) {
		while (*p == ' ') {
			p++;
		}
		if (*p == 'x') {
			h->valid[ear][i] = false;
			p++;
		} else {
			char *end;
			long v = strtol(p, &end, 10);
			if (end == p) {
				break;
			}
			h->threshold_tenths[ear][i] = (int)v;
			h->valid[ear][i] = true;
			p = end;
		}
		while (*p == ',' || *p == ' ') {
			p++;
		}
	}
}

// Defaults for anything a file leaves out: the player's own defaults, so a
// profile from an older build, or a hand-written one, still loads sensibly.
static void settings_defaults(sound_settings_t *s) {
	memset(s, 0, sizeof(*s));
	s->eq_width = EQ_WIDTH_NORMAL;
	for (int b = 0; b < PEQ_BANDS; b++) {
		s->peq[b].type = PEQ_TYPE_PEAK;
		s->peq[b].freq = 1000;
		s->peq[b].q_cent = PEQ_Q_DEFAULT;
	}
	s->mseb_range = MSEB_RANGE_DEFAULT;
	s->soundfield_width = SOUNDFIELD_WIDTH_DEFAULT;
	s->crossfeed_level = CROSSFEED_LEVEL_DEFAULT;
	s->crossfeed_cutoff = CROSSFEED_CUTOFF_DEFAULT;
	s->crossfeed_delay = CROSSFEED_DELAY_DEFAULT;
	s->harmonic_level = HARMONIC_LEVEL_DEFAULT;
}

bool soundprofile_load(const char *name, sound_profile_t *p) {
	char path[512];
	if (!profile_path(name, path, sizeof(path))) {
		return false;
	}
	FILE *f = fopen(path, "r");
	if (!f) {
		return false;
	}
	memset(p, 0, sizeof(*p));
	snprintf(p->name, sizeof(p->name), "%s", name);
	p->type = -1;
	p->strength = 100;
	settings_defaults(&p->s);
	sound_settings_t *s = &p->s;

	char line[512], sec[32] = "";
	while (fgets(line, sizeof(line), f)) {
		trim(line);
		if (!line[0] || line[0] == '#' || line[0] == ';') {
			continue;
		}
		if (line[0] == '[') {
			char *close = strchr(line, ']');
			if (close) {
				*close = '\0';
			}
			snprintf(sec, sizeof(sec), "%s", line + 1);
			continue;
		}
		char *eq = strchr(line, '=');
		if (!eq) {
			continue;
		}
		*eq = '\0';
		char k[64];
		snprintf(k, sizeof(k), "%s", line);
		trim(k);
		char *v = eq + 1;
		trim(v);
		int iv = atoi(v);

#define IS(section, key) (strcmp(sec, section) == 0 && strcmp(k, key) == 0)
		if (IS("profile", "type")) {
			for (int t = 0; t < TUNE_TYPES; t++) {
				if (strcmp(v, TYPE_WORD[t]) == 0) {
					p->type = t;
				}
			}
		} else if (IS("eq", "enabled")) {
			s->eq_on = iv != 0;
		} else if (IS("eq", "width")) {
			s->eq_width = iv;
		} else if (IS("eq", "bands")) {
			parse_list(v, s->eq_tenths, EQ_BANDS);
		} else if (IS("peq", "enabled")) {
			s->peq_on = iv != 0;
		} else if (IS("peq", "preamp")) {
			s->peq_preamp = iv;
		} else if (strcmp(sec, "peq") == 0 && strncmp(k, "band", 4) == 0) {
			// band3 = on,type,freq,gain,q
			int idx = atoi(k + 4), f5[5];
			if (idx >= 0 && idx < PEQ_BANDS && parse_list(v, f5, 5) == 5) {
				s->peq[idx] = (peq_band_t){f5[0] != 0, f5[1], f5[2], f5[3], f5[4]};
			}
		} else if (IS("mseb", "enabled")) {
			s->mseb_on = iv != 0;
		} else if (IS("mseb", "range")) {
			s->mseb_range = iv;
		} else if (IS("mseb", "values")) {
			parse_list(v, s->mseb, MSEB_BANDS);
		} else if (IS("soundfield", "enabled")) {
			s->soundfield_on = iv != 0;
		} else if (IS("soundfield", "width")) {
			s->soundfield_width = iv;
		} else if (IS("crossfeed", "enabled")) {
			s->crossfeed_on = iv != 0;
		} else if (IS("crossfeed", "level")) {
			s->crossfeed_level = iv;
		} else if (IS("crossfeed", "cutoff")) {
			s->crossfeed_cutoff = iv;
		} else if (IS("crossfeed", "delay")) {
			s->crossfeed_delay = iv;
		} else if (IS("mono", "enabled")) {
			s->mono_on = iv != 0;
		} else if (IS("balance", "enabled")) {
			s->balance_on = iv != 0;
		} else if (IS("balance", "value")) {
			s->balance = iv;
		} else if (IS("harmonic", "enabled")) {
			s->harmonic_on = iv != 0;
		} else if (IS("harmonic", "level")) {
			s->harmonic_level = iv;
		} else if (IS("dac", "filter")) {
			s->dac_filter = iv;
		} else if (IS("tuning", "strength")) {
			p->tuned = true;
			p->strength = iv;
		} else if (IS("tuning", "balance")) {
			p->balance_ok = iv != 0;
		} else if (IS("tuning", "tastes")) {
			p->tuned = true;
			parse_list(v, p->tastes, TUNE_TASTES);
		} else if (IS("hearing", "left")) {
			p->hearing.done = true;
			parse_hearing(v, &p->hearing, TUNE_EAR_LEFT);
		} else if (IS("hearing", "right")) {
			p->hearing.done = true;
			parse_hearing(v, &p->hearing, TUNE_EAR_RIGHT);
		}
#undef IS
	}
	fclose(f);
	return true;
}

bool soundprofile_save(const sound_profile_t *p) {
	char path[512], temp[520];
	if (!profile_path(p->name, path, sizeof(path)) || !ensure_dir()) {
		return false;
	}
	FILE *f = open_atomic(path, temp, sizeof(temp));
	if (!f) {
		return false;
	}
	const sound_settings_t *s = &p->s;
	fprintf(f, "# Sonix sound profile. Written by the player; hand edits are read back.\n");
	fprintf(f, "# EQ gains and balance are in tenths of a dB; widths in hundredths.\n\n");
	fprintf(f, "[profile]\n");
	if (p->type >= 0 && p->type < TUNE_TYPES) {
		fprintf(f, "type = %s\n", TYPE_WORD[p->type]);
	}
	fprintf(f, "\n[eq]\nenabled = %d\nwidth = %d\n", s->eq_on, s->eq_width);
	write_list(f, "bands", s->eq_tenths, EQ_BANDS);
	fprintf(f, "\n[peq]\nenabled = %d\npreamp = %d\n", s->peq_on, s->peq_preamp);
	fprintf(f, "# band = on, type (0 peak, 1 low shelf, 2 high shelf, 3 low-pass, 4 high-pass), Hz, gain, Q x100\n");
	for (int b = 0; b < PEQ_BANDS; b++) {
		const peq_band_t *x = &s->peq[b];
		fprintf(f, "band%d = %d,%d,%d,%d,%d\n", b, x->on, x->type, x->freq, x->gain_tenths, x->q_cent);
	}
	fprintf(f, "\n[mseb]\nenabled = %d\nrange = %d\n", s->mseb_on, s->mseb_range);
	write_list(f, "values", s->mseb, MSEB_BANDS);
	fprintf(f, "\n[soundfield]\nenabled = %d\nwidth = %d\n", s->soundfield_on, s->soundfield_width);
	fprintf(f, "\n[crossfeed]\nenabled = %d\nlevel = %d\ncutoff = %d\ndelay = %d\n", s->crossfeed_on,
			s->crossfeed_level, s->crossfeed_cutoff, s->crossfeed_delay);
	fprintf(f, "\n[mono]\nenabled = %d\n", s->mono_on);
	fprintf(f, "\n[balance]\nenabled = %d\nvalue = %d\n", s->balance_on, s->balance);
	fprintf(f, "\n[harmonic]\nenabled = %d\nlevel = %d\n", s->harmonic_on, s->harmonic_level);
	fprintf(f, "\n[dac]\nfilter = %d\n", s->dac_filter);
	if (p->tuned) {
		fprintf(f, "\n[tuning]\n# what the guided setup chose: steps of bass, treble, warmth, space, vocals\n");
		fprintf(f, "strength = %d\nbalance = %d\n", p->strength, p->balance_ok);
		write_list(f, "tastes", p->tastes, TUNE_TASTES);
	}
	if (p->hearing.done) {
		fprintf(f, "\n[hearing]\n# quietest tone heard, tenths of a dB below full scale, at");
		for (int i = 0; i < TUNE_TEST_FREQS; i++) {
			fprintf(f, " %d", tune_test_freq[i]);
		}
		fprintf(f, " Hz\n");
		write_hearing(f, "left", &p->hearing, TUNE_EAR_LEFT);
		write_hearing(f, "right", &p->hearing, TUNE_EAR_RIGHT);
	}
	if (!close_atomic(f, temp, path)) {
		return false;
	}
	if (strcmp(p->name, active) == 0) {
		active_saved = *p;
		active_saved_ok = true;
	}
	return true;
}

bool soundprofile_delete(const char *name) {
	char path[512];
	if (!profile_path(name, path, sizeof(path)) || unlink(path) != 0) {
		return false;
	}
	bool changed = false;
	for (int i = 0; i < route_count; i++) {
		if (strcmp(routes[i].profile, name) == 0) {
			routes[i].profile[0] = '\0';
			changed = true;
		}
	}
	if (changed) {
		routes_save();
	}
	if (strcmp(active, name) == 0) {
		soundprofile_deactivate();
	}
	return true;
}

static int cmp_names(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }

int soundprofile_for_each(soundprofile_name_cb_t cb, void *user) {
	if (!dir[0]) {
		return 0;
	}
	DIR *d = opendir(dir);
	if (!d) {
		return 0;
	}
	// Gathered and sorted first: readdir's order on FAT is the order the files
	// were made, which is no order at all to somebody looking for a name.
	char *names[128];
	int n = 0;
	struct dirent *e;
	while ((e = readdir(d)) != NULL && n < 128) {
		size_t len = strlen(e->d_name);
		if (len > 8 && strcmp(e->d_name + len - 8, ".profile") == 0 && e->d_name[0] != '.') {
			names[n] = strndup(e->d_name, len - 8);
			if (names[n]) {
				n++;
			}
		}
	}
	closedir(d);
	qsort(names, (size_t)n, sizeof(char *), cmp_names);
	int listed = 0;
	bool go = true;
	for (int i = 0; i < n; i++) {
		if (go) {
			listed++;
			go = cb(names[i], user);
		}
		free(names[i]);
	}
	return listed;
}

// ===========================================================================
// The profile in use
// ===========================================================================

static void set_active(const char *name) {
	snprintf(active, sizeof(active), "%s", name ? name : "");
	config_set("profiles", "active", active);
	config_save();
}

const char *soundprofile_active(void) { return active; }

bool soundprofile_activate(const char *name) {
	sound_profile_t p;
	if (!soundprofile_load(name, &p)) {
		return false;
	}
	set_active(name);
	active_saved = p;
	active_saved_ok = true;
	soundprofile_apply_settings(&p.s);
	printf("soundprofile: '%s' in use\n", name);
	return true;
}

void soundprofile_deactivate(void) {
	set_active("");
	active_saved_ok = false;
}

bool soundprofile_modified(void) {
	if (!active[0] || !active_saved_ok) {
		return false;
	}
	sound_settings_t now;
	soundprofile_capture(&now);
	return !soundprofile_settings_equal(&now, &active_saved.s);
}

bool soundprofile_save_active(void) {
	if (!active[0] || !active_saved_ok) {
		return false;
	}
	sound_profile_t p = active_saved;
	soundprofile_capture(&p.s);
	return soundprofile_save(&p);
}

bool soundprofile_revert(void) {
	if (!active[0] || !active_saved_ok) {
		return false;
	}
	soundprofile_apply_settings(&active_saved.s);
	return true;
}

// ===========================================================================
// Outputs and automatic switching
// ===========================================================================

void soundprofile_current_route(sp_route_t *out) {
	memset(out, 0, sizeof(*out));
	char dev[160];
	audio_get_output_device(dev, sizeof(dev));

	if (strncmp(dev, "bluealsa", 8) == 0) {
		// "bluealsa:DEV=A0:B1:C2:D3:E4:F5,PROFILE=a2dp": the address is in the
		// device name itself, so this is exactly the device the sound goes to.
		char mac[BT_MAC_MAX] = "";
		const char *at = strstr(dev, "DEV=");
		if (at) {
			at += 4;
			int n = 0;
			while (at[n] && at[n] != ',' && n < BT_MAC_MAX - 1) {
				mac[n] = at[n];
				n++;
			}
			mac[n] = '\0';
		}
		bt_device_t d;
		memset(&d, 0, sizeof(d));
		bool connected = bluetooth_connected_device(&d);
		if (!mac[0] && connected) {
			snprintf(mac, sizeof(mac), "%s", d.mac);
		}
		char compact[BT_MAC_MAX] = "";
		int j = 0;
		for (int i = 0; mac[i] && j < BT_MAC_MAX - 1; i++) {
			if (isxdigit((unsigned char)mac[i])) {
				compact[j++] = (char)toupper((unsigned char)mac[i]);
			}
		}
		compact[j] = '\0';
		out->kind = SP_ROUTE_BLUETOOTH;
		snprintf(out->key, sizeof(out->key), "bt_%s", compact);
		if (connected && strcasecmp(d.mac, mac) == 0 && d.name[0]) {
			snprintf(out->label, sizeof(out->label), "%s", d.name);
		} else {
			route_entry_t *known = route_find(out->key);
			snprintf(out->label, sizeof(out->label), "%s", known && known->label[0] ? known->label : mac);
		}
		return;
	}

	if (strncmp(dev, "plughw:", 7) == 0) {
		char name[80];
		usbaudio_card_name(name, sizeof(name));
		char compact[40];
		int j = 0;
		for (int i = 0; name[i] && j < (int)sizeof(compact) - 1; i++) {
			if (isalnum((unsigned char)name[i])) {
				compact[j++] = name[i];
			}
		}
		compact[j] = '\0';
		out->kind = SP_ROUTE_USB;
		snprintf(out->key, sizeof(out->key), "usb_%s", compact[0] ? compact : "dac");
		snprintf(out->label, sizeof(out->label), "%s", name[0] ? name : "USB DAC");
		return;
	}

	if (lineout_is_active()) {
		out->kind = SP_ROUTE_LINEOUT;
		snprintf(out->key, sizeof(out->key), "lineout");
		return;
	}

	out->kind = SP_ROUTE_WIRED;
	snprintf(out->key, sizeof(out->key), "wired");
}

bool soundprofile_auto_enabled(void) { return config_get_bool("profiles", "auto_switch", true); }

void soundprofile_set_auto_enabled(bool on) {
	config_set_bool("profiles", "auto_switch", on);
	config_save();
}

bool soundprofile_available(void) { return dir[0] != '\0'; }

void soundprofile_init(const char *sd_root) {
	if (!sd_root || !sd_root[0]) {
		dir[0] = '\0';
		return;
	}
	snprintf(dir, sizeof(dir), "%s/.local/profiles", sd_root);
	routes_load();

	// The profile that was in use when the player last ran. Its file is read so
	// "modified" has something to compare with; the settings themselves are
	// already in force, from device_config.ini.
	snprintf(active, sizeof(active), "%s", config_get("profiles", "active", ""));
	active_saved_ok = active[0] && soundprofile_load(active, &active_saved);
	if (active[0] && !active_saved_ok) {
		active[0] = '\0'; // its file is gone
	}
}

// The output the last tick saw; empty before the first.
static char last_route[SOUNDPROFILE_KEY_MAX];

void soundprofile_tick(void) {
	if (!dir[0] || paused) {
		return;
	}
	sp_route_t r;
	soundprofile_current_route(&r);
	if (strcmp(r.key, last_route) == 0) {
		return; // nothing moved: the cost of a tick is one string compare
	}
	bool first = !last_route[0];
	snprintf(last_route, sizeof(last_route), "%s", r.key);

	// Remember a device's name the first time it turns up, so the outputs list
	// can show it later, and so a newcomer can be offered a setup once.
	bool is_new = false;
	if (r.kind == SP_ROUTE_BLUETOOTH || r.kind == SP_ROUTE_USB) {
		route_entry_t *e = route_find(r.key);
		if (!e) {
			is_new = true;
			e = route_get(r.key);
		}
		if (e && r.label[0] && strcmp(e->label, r.label) != 0) {
			snprintf(e->label, sizeof(e->label), "%s", r.label);
			routes_save();
		}
	}

	if (!soundprofile_auto_enabled()) {
		return;
	}

	const char *want = soundprofile_binding(r.key);
	if (!want) {
		want = soundprofile_binding(SP_ROUTE_OTHER_KEY);
	}
	if (want && !soundprofile_exists(want)) {
		want = NULL; // assigned, but its file has been deleted by hand
	}

	// At start-up the settings in force are the ones the player was switched
	// off with, so only a different assignment changes anything.
	if (want && strcmp(want, active) == 0) {
		return;
	}

	// Tuning by ear while listening is kept: whatever was changed while the
	// last profile was in use goes into it before another takes over.
	if (!first && active[0] && soundprofile_modified()) {
		printf("soundprofile: keeping the edits made to '%s'\n", active);
		soundprofile_save_active();
	}

	if (want) {
		char name[SOUNDPROFILE_NAME_MAX + 1];
		snprintf(name, sizeof(name), "%s", want);
		if (soundprofile_activate(name) && !first) {
			notify(SP_EVENT_SWITCHED, name, &r);
		}
		return;
	}

	// No profile for this output. The sound stays as it is; but a profile that
	// was put in place for another output no longer describes what is heard,
	// and edits made now must not be saved into it on the next switch.
	if (!first && active[0]) {
		bool bound_elsewhere = false;
		for (int i = 0; i < route_count; i++) {
			if (strcmp(routes[i].profile, active) == 0) {
				bound_elsewhere = true;
			}
		}
		if (bound_elsewhere) {
			soundprofile_deactivate();
		}
	}
	if (is_new && !first) {
		notify(SP_EVENT_NEW_OUTPUT, NULL, &r);
	}
}
