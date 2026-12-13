#ifndef PROFILEPAGE_H
#define PROFILEPAGE_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// Settings > Music > Sound profiles: the window that creates, watches, edits
// and saves sound profiles (system/audio/soundprofile.h).
//
//   - what is playing through right now, which profile is in use, and whether
//     its settings have been changed since it was saved (Save / Revert);
//   - the switch for changing profile automatically by output;
//   - the guided setup (profilewizard.c) and "save the current sound";
//   - every profile, each opening a page to use, assign, retune or delete it;
//   - every output the player has seen, and which profile each one uses.
//
// It also answers the profile engine's notices: a toast when the output
// changed and a profile followed, and an offer to set one up the first time a
// new Bluetooth device or USB DAC is heard.

void profilepage_init(gui_config_t *cfg);
lv_obj_t *profilepage_screen(void);

// The active profile's name for the Music settings row, or the "none" word.
const char *profilepage_active_text(void);

// A small bar picture of the ten graphic-EQ bands, -12..+12 dB around a 0 dB
// line, with the band frequencies under it. Shared with the guided setup.
lv_obj_t *profilepage_eq_bars(lv_obj_t *parent, const int tenths[10]);
void profilepage_eq_bars_set(lv_obj_t *bars, const int tenths[10]);

#endif /* PROFILEPAGE_H */
