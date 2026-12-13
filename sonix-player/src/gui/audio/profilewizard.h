#ifndef PROFILEWIZARD_H
#define PROFILEWIZARD_H

#include <stdbool.h>

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// The guided sound setup: a few minutes of questions that end in a sound
// profile made for this listener and this pair of headphones or speaker.
//
//   1. What is playing through (detected) and what kind of device it is.
//   2. Set the usual listening volume on a song.
//   3. A hearing check (headphones and earbuds only): soft beeps get louder,
//      one ear at a time, and the listener taps when they hear one.
//   4. Listening choices on their own music: Option 1 or Option 2, for bass,
//      treble, vocals, warmth and space.
//   5. Review the result, set how strong the hearing correction is, name it,
//      and choose whether this output should switch to it by itself.
//
// The arithmetic is in system/audio/soundtune.c; this file is only the pages.
// Leaving at any point before saving puts the sound back as it was.

void profilewizard_init(gui_config_t *cfg);

// Starts the setup. `name` (may be NULL) is a profile being set up again: it is
// offered as the name and saving over it needs no question. `type` is that
// profile's tune_type_t, or -1 to choose from the output.
void profilewizard_open(const char *name, int type);

// True from open until the setup is saved or left.
bool profilewizard_running(void);

#endif /* PROFILEWIZARD_H */
