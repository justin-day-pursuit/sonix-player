#include "main_menu.h"

#include <stdint.h>

#include "src/gui/bluetooth/btsettings.h"
#include "src/gui/library/audiobooks.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/shell/gui.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/morepage.h"
#include "src/gui/library/music.h"
#include "src/gui/settings/settings.h"
#include "src/gui/streaming/streaming.h"
#include "src/gui/wireless/wireless.h"
#include "src/gui/shell/switcher.h"

#include "lvgl/lvgl.h"

lv_obj_t *main_menu_screen;

void main_menu_init(gui_config_t *cfg) {
	// Music and Audiobooks both open with the card out or at a computer, and
	// say so on their own page.
	const grid_entry_t entries[] = {
		{"music", &icon_menu_music, &music_screen},
#if !SONIX_SLIM
		// Left out of the slim build (SONIX_SLIM, see the Makefile): no streaming, so no tile.
		{"streaming", &icon_menu_streaming, &streaming_screen},
#endif
#if SONIX_SLIM
		// The slim build has no Wi-Fi, so no Wireless page to hold Bluetooth: its
		// tile opens the Bluetooth page itself, in the place Wireless had.
		{"bluetooth", &icon_menu_bluetooth, &btsettings_screen},
#else
		{"wireless", &icon_menu_wireless, &wireless_screen},
#endif
		{"audiobooks", &icon_menu_audiobooks, &audiobooks_screen},
		// The door to the More page, which holds the DAC and anything else
		// that does not fit. The main menu has exactly six tiles, and one of
		// them has to be able to keep growing.
		{"more", &icon_menu_more, &morepage_screen},
		{"settings", &icon_menu_settings, &settings_screen},
	};

	gridpage_build(main_menu_screen, cfg, entries, (int)(sizeof(entries) / sizeof(entries[0])), 2, 3, false);
}
