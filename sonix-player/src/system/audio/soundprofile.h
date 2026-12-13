#ifndef SOUNDPROFILE_H
#define SOUNDPROFILE_H

#include <stdbool.h>

#include "src/system/audio/eq.h"
#include "src/system/audio/soundtune.h"

// ---------------------------------------------------------------------------
// Sound profiles, and switching them by output
// ---------------------------------------------------------------------------
//
// A sound profile is a snapshot of every setting that shapes the sound:
//
//   graphic EQ (on, width, ten bands)     parametric EQ (on, preamp, ten bands)
//   MSEB (on, range, ten sliders)         soundfield (on, width)
//   crossfeed (on, level, cutoff, delay)  mono
//   balance (on, value)                   Harmonic Controller (on, level)
//   the DAC's digital filter
//
// Volume and gain are deliberately NOT in it: the player already keeps a
// volume per output (alsa-controls.h), and a profile that could change the
// loudness by itself is how somebody gets a full-volume surprise in their ears.
//
// A profile made by the guided setup also keeps what the setup learned (the
// hearing check and the listening choices), so the strength of the hearing
// correction can be changed later without redoing the check.
//
// Where things are kept, all readable in a text editor:
//
//   <card>/.local/profiles/<name>.profile   one file per profile
//   <card>/.local/profiles/routes.ini       which output uses which profile
//   device_config.ini, [profiles]           active = the profile in use
//                                           auto_switch = 1 or 0
//
// Outputs ("routes") are told apart like this:
//
//   wired      the headphone socket. It cannot tell one pair of headphones
//              from another, so it has one profile: the one last given to it.
//   lineout    the socket in line-out mode, feeding an amplifier.
//   bt_<MAC>   one Bluetooth device, by its address, so every pair of
//              headphones and every speaker can have its own.
//   usb_<name> one USB DAC, by the name it gives itself.
//   other      the fallback for any output that has no profile of its own.
//
// Automatic switching: the Bluetooth page's routing watcher calls
// soundprofile_tick() once a second. When the output changes, the profile given
// to the new output is applied. Edits made while a profile is in use are saved
// into it when the output changes away, so tuning by ear while listening is
// never lost. An output with no profile, and no fallback, leaves the sound as
// it is.

#define SOUNDPROFILE_NAME_MAX 64
#define SOUNDPROFILE_KEY_MAX 48
#define SOUNDPROFILE_LABEL_MAX 96

// Every setting a profile carries.
typedef struct {
	bool eq_on;
	int eq_width;
	int eq_tenths[EQ_BANDS];

	bool peq_on;
	int peq_preamp;
	peq_band_t peq[PEQ_BANDS];

	bool mseb_on;
	int mseb_range;
	int mseb[MSEB_BANDS];

	bool soundfield_on;
	int soundfield_width;

	bool crossfeed_on;
	int crossfeed_level, crossfeed_cutoff, crossfeed_delay;

	bool mono_on;

	bool balance_on;
	int balance;

	bool harmonic_on;
	int harmonic_level;

	int dac_filter;
} sound_settings_t;

typedef struct {
	char name[SOUNDPROFILE_NAME_MAX + 1];
	int type; // tune_type_t, or -1 when the profile was saved by hand
	sound_settings_t s;

	// What the guided setup learned, when it made this profile.
	bool tuned;
	tune_hearing_t hearing;
	int tastes[TUNE_TASTES];
	int strength;	 // percent of the hearing correction applied, 0..150
	bool balance_ok; // the listener accepted the suggested balance
} sound_profile_t;

// What kind of output a route is.
typedef enum {
	SP_ROUTE_WIRED = 0,
	SP_ROUTE_LINEOUT,
	SP_ROUTE_BLUETOOTH,
	SP_ROUTE_USB,
	SP_ROUTE_OTHER, // the fallback entry, not a real output
} sp_route_kind_t;

typedef struct {
	char key[SOUNDPROFILE_KEY_MAX];		// "wired", "bt_A0B1C2D3E4F5", ...
	char label[SOUNDPROFILE_LABEL_MAX]; // a device's own name; empty for wired, line out and other
	sp_route_kind_t kind;
} sp_route_t;

#define SP_ROUTE_OTHER_KEY "other"

// Where the profiles live. Call once the card's root is known. Also reads which
// profile was in use.
void soundprofile_init(const char *sd_root);

// False while there is nowhere to keep profiles (no card).
bool soundprofile_available(void);

// ---- the settings themselves ----

// The settings in force right now.
void soundprofile_capture(sound_settings_t *out);

// Puts every setting in place at once, writing the settings file a single time.
void soundprofile_apply_settings(const sound_settings_t *s);

bool soundprofile_settings_equal(const sound_settings_t *a, const sound_settings_t *b);

// Lays what the guided setup decided (soundtune.h) over `base`: the graphic EQ
// curve, crossfeed or soundfield, and -- only with `apply_balance`, when the
// listener has agreed to the suggestion -- the balance. Everything else (the
// parametric EQ with its headphone correction, MSEB, Harmonic, mono, the DAC
// filter) stays as it is in `base`.
void soundprofile_compose(const sound_settings_t *base, const tune_result_t *r, bool apply_balance,
						  sound_settings_t *out);

// ---- profile files ----

// Names may not contain / \ : * ? " < > | (they become file names).
bool soundprofile_name_ok(const char *name);
// A device name made fit to be a profile name: the characters above replaced.
void soundprofile_name_from(const char *text, char *out, int out_size);

bool soundprofile_exists(const char *name);
bool soundprofile_load(const char *name, sound_profile_t *out);
bool soundprofile_save(const sound_profile_t *p);
// Deletes the file and every output assignment that pointed at it.
bool soundprofile_delete(const char *name);

// Lists the profiles in alphabetical order; return false from the callback to
// stop early. Returns how many were listed.
typedef bool (*soundprofile_name_cb_t)(const char *name, void *user);
int soundprofile_for_each(soundprofile_name_cb_t cb, void *user);

// ---- the profile in use ----

// "" when none.
const char *soundprofile_active(void);

// Loads the profile, applies it and marks it as in use. False when it cannot
// be read.
bool soundprofile_activate(const char *name);

// Marks no profile as in use, leaving the sound as it is.
void soundprofile_deactivate(void);

// True when the settings in force differ from the active profile's file.
bool soundprofile_modified(void);

// Writes the settings in force into the active profile.
bool soundprofile_save_active(void);

// Puts the active profile's saved settings back.
bool soundprofile_revert(void);

// ---- outputs ----

// The output the sound is going to right now.
void soundprofile_current_route(sp_route_t *out);

// The profile given to an output, or NULL.
const char *soundprofile_binding(const char *route_key);

// Gives an output a profile (NULL or "" takes it away). `label` is the device's
// name, remembered so the outputs list can show it while it is not connected;
// NULL keeps what was remembered.
void soundprofile_bind(const char *route_key, const char *label, const char *profile);

// Every output that has a profile, or that has been seen and has a name.
typedef bool (*soundprofile_route_cb_t)(const sp_route_t *route, const char *profile, void *user);
int soundprofile_for_each_route(soundprofile_route_cb_t cb, void *user);

// The outputs a profile is given to, as display text joined by ", " (wired
// and line out come out as the words the caller passes).
void soundprofile_routes_of(const char *profile, const char *wired_word, const char *lineout_word,
							const char *other_word, char *out, int out_size);

// ---- automatic switching ----

bool soundprofile_auto_enabled(void);
void soundprofile_set_auto_enabled(bool on);

// While paused, tick() does nothing: the guided setup pauses it so a headphone
// reconnecting mid-test does not swap the settings under it.
void soundprofile_pause(bool paused);

// What tick() reports to the interface.
typedef enum {
	SP_EVENT_APPLIED,	  // settings were changed under the pages: repaint them
	SP_EVENT_SWITCHED,	  // the output changed and `profile` was put in place
	SP_EVENT_NEW_OUTPUT,  // a Bluetooth or USB device never seen before, with no profile
} sp_event_t;

typedef void (*soundprofile_notify_cb_t)(sp_event_t event, const char *profile, const sp_route_t *route);
void soundprofile_set_notify(soundprofile_notify_cb_t cb);

// Once a second, on the interface thread (the routing watcher calls it).
void soundprofile_tick(void);

#endif /* SOUNDPROFILE_H */
