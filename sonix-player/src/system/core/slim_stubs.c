// Stand-ins for the features the slim build leaves out.
//
// The slim build (SONIX_SLIM=1, see the top of the Makefile) does not compile
// the games, the ebook reader, LRCLIB lyrics search, the Last.fm and
// ListenBrainz scrobblers, streaming (Tidal, Qobuz, radio, podcasts), or the
// network: Wi-Fi, AirPlay, DLNA, SonixLink, Wi-Fi transfer, HTTP, TLS and the
// update over the internet. A few
// parts of the player that stay still ask those features a question -- "is a
// game running?", "is the radio playing?", "does a scrobbler want the
// network?" -- or tell them something at startup. Rather than editing each of
// those places, this file gives every such call the answer a player without
// the feature would give: no, nothing, nobody.
//
// Each stand-in has exactly the name and signature of the real function, taken
// from the feature's own header (still in the tree), so the callers compile
// unchanged. With SONIX_SLIM=0 this whole file compiles to nothing and the
// real functions are used.
//
// Adding one: when a slim build fails to link with "undefined reference to
// `something`", find `something` in the left-out feature's header, include
// that header here and add a stand-in that does nothing and answers "no".

#if SONIX_SLIM

#include <stdbool.h>
#include <stddef.h>

#include "src/system/gearboy/gbdb.h"
#include "src/system/gearboy/gearboy.h"
#include "src/system/lastfm/lastfm.h"
#include "src/system/listenbrainz/listenbrainz.h"
#include "src/system/streaming/podcast.h"
#include "src/system/streaming/podcastcache.h"
#include "src/system/streaming/podcastdl.h"
#include "src/system/streaming/podcaststate.h"
#include "src/system/streaming/podcastsubs.h"
#include "src/system/streaming/qobuz.h"
#include "src/system/streaming/qobuzcache.h"
#include "src/system/streaming/qobuzsync.h"
#include "src/system/streaming/radio.h"
#include "src/system/streaming/streamkeys.h"
#include "src/system/streaming/streamturn.h"
#include "src/system/streaming/tidal.h"
#include "src/system/streaming/tidalcache.h"
#include "src/system/streaming/tidalsync.h"
#include "src/system/device/ota.h"
#include "src/system/net/tls.h"
#include "src/system/net/webcgi.h"
#include "src/system/net/wifi.h"
#include "src/system/net/wifitransfer.h"
#include "src/system/remote/airplay.h"
#include "src/system/remote/dlna.h"
#include "src/system/remote/sonixlink.h"
#include "src/system/remote/sonixlink_bt.h"

// --- Games (Gearboy) --------------------------------------------------------

// Asked by the power code before standby and by the player before it takes the
// audio: there is never a game holding either.
bool gearboy_running(void) { return false; }

// Told at startup and when the card changes where to look for game files.
// There is no game library to point anywhere.
void gbdb_set_root(const char *sd_root) { (void)sd_root; }

// --- Scrobbling (Last.fm, ListenBrainz) -------------------------------------

// Called once at startup to load accounts and queued plays: there are none.
void lastfm_init(void) {}
void listenbrainz_init(void) {}

// Asked by the play counter whether to pass each finished play on. Always no,
// so the play counts on the card are kept and nothing is sent anywhere.
bool lastfm_active(void) { return false; }
bool listenbrainz_active(void) { return false; }

// Never called while the two above answer no; here so the play counter links.
void lastfm_note_play(const playcount_play_t *now) { (void)now; }
void listenbrainz_note_play(const playcount_play_t *now) { (void)now; }

// Asked by the power code whether Wi-Fi must stay up for a pending upload, which
// would hold off standby. Nothing is ever pending.
bool lastfm_network_wanted(void) { return false; }
bool listenbrainz_network_wanted(void) { return false; }

// --- Streaming: startup ----------------------------------------------------
//
// main.c and the card watcher (system.c) set these up at boot and whenever the
// card changes. With no streaming there is nothing to load, open or point at
// the card.

void streamkeys_init(void) {}
void qobuz_init(void) {}
void tidal_init(void) {}
bool radio_store_open(const char *sd_root) { (void)sd_root; return false; }
void radio_store_close(void) {}
void radio_store_reopen_if_replaced(void) {}
void qobuzcache_set_root(const char *sd_root) { (void)sd_root; }
void tidalcache_set_root(const char *sd_root) { (void)sd_root; }
void podcastcache_set_root(const char *sd_root) { (void)sd_root; }
void podcastsubs_set_root(const char *sd_root) { (void)sd_root; }
void podcaststate_set_root(const char *sd_root) { (void)sd_root; }
void podcastsubs_reload_if_replaced(void) {}

// main.c drops library rows that point into these caches at boot. NULL means
// "no such folder"; library_forget_under() ignores it and removes nothing.
const char *qobuzcache_dir(void) { return NULL; }
const char *tidalcache_dir(void) { return NULL; }

// --- Streaming: "is anything streaming?" ------------------------------------
//
// Asked by the player, the quick panel, the metronome, the play counter, the
// power code and the playback state. Nothing ever is, so every one of them
// takes its ordinary, local-file path.

bool radio_is_active(void) { return false; }
bool radio_is_playing(void) { return false; }
bool radio_is_connecting(void) { return false; }
bool radio_can_step(void) { return false; }
unsigned radio_now_serial(void) { return 0; }
bool radio_list_position(int *index_out, int *count_out) { (void)index_out; (void)count_out; return false; }
bool radio_current_station(radio_station_t *out) { (void)out; return false; }
bool radio_fav_contains(const char *uuid) { (void)uuid; return false; }
// Fills in "nothing playing": every field empty or zero.
void radio_get_now(radio_now_t *out) {
	if (out) {
		*out = (radio_now_t){0};
	}
}

// Busy with a download, or holding the network: never, so standby is never
// held off on their account.
bool podcastdl_busy(void) { return false; }
long long podcastcache_downloading_id(void) { return 0; }
long qobuzcache_downloading_id(void) { return 0; }
long tidalcache_downloading_id(void) { return 0; }
bool podcastcache_network_wanted(void) { return false; }
bool qobuzcache_network_wanted(void) { return false; }
bool tidalcache_network_wanted(void) { return false; }

// Whether a file on the card is a downloaded episode or stream track. None is:
// every file is an ordinary local file.
bool podcastcache_is_episode(const char *path) { (void)path; return false; }
bool podcastcache_owns(const char *path) { (void)path; return false; }
bool qobuzcache_owns(const char *path) { (void)path; return false; }
bool tidalcache_owns(const char *path) { (void)path; return false; }
bool podcastcache_feed_id(const char *path, long long *out) { (void)path; (void)out; return false; }
bool podcastcache_tag(const char *path, const char *key, char *out, size_t size) {
	(void)path; (void)key; (void)out; (void)size;
	return false;
}
bool podcastcache_ensure_cover(const char *path) { (void)path; return false; }
bool qobuzcache_album_id(const char *path, char *out, size_t size) { (void)path; (void)out; (void)size; return false; }
bool tidalcache_album_id(const char *path, char *out, size_t size) { (void)path; (void)out; (void)size; return false; }
// 0 is "not a stream track": every caller tests for > 0.
long qobuzcache_track_id(const char *path) { (void)path; return 0; }
long tidalcache_track_id(const char *path) { (void)path; return 0; }

// --- Streaming: podcast playback settings -----------------------------------
//
// Only ever applied to a podcast episode, which never plays. Answered with the
// neutral values anyway, in case something reads them: normal speed (1.0x,
// 1000 permille), and -1 for "no saved place to resume from".

double podcast_speed(void) { return 1.0; }
int podcast_speed_permille(void) { return 1000; }
void podcast_set_speed_permille(int permille) { (void)permille; }
bool podcast_stop_at_episode_end(void) { return false; }
double podcaststate_resume_point(const char *path) { (void)path; return -1.0; }

// --- Streaming: actions -----------------------------------------------------
//
// Every one of these is offered only for a radio station, a podcast episode or
// a Tidal/Qobuz track, none of which can be playing, so they are never reached.
// Each does nothing. The sync ones never call their `done` callback: the
// screens that would wait for it cannot be opened.

int podcast_skip_back(void) { return 0; }
int podcast_skip_forward(void) { return 0; }
void radio_clear(void) {}
void radio_stop(void) {}
bool radio_resume(void) { return false; }
bool radio_step(int step) { (void)step; return false; }
void radio_fav_add(const radio_station_t *station) { (void)station; }
void radio_fav_remove(const char *uuid) { (void)uuid; }
void podcaststate_note(const char *path, double seconds, double total, bool force) {
	(void)path; (void)seconds; (void)total; (void)force;
}
void podcaststate_flush(void) {}
void podcastcache_write_sidecars(long long episode_id, const char *mime, const char *title, const char *feed_title,
								 long long feed_id, const char *feed_author, const char *feed_image,
								 const char *cover_url, bool fetch_cover_now) {
	(void)episode_id; (void)mime; (void)title; (void)feed_title; (void)feed_id;
	(void)feed_author; (void)feed_image; (void)cover_url; (void)fetch_cover_now;
}
void podcastsubs_follow(const podcast_feed_t *feed) { (void)feed; }
void podcastsubs_unfollow(long long feed_id) { (void)feed_id; }
bool podcastsubs_is_followed(long long feed_id) { (void)feed_id; return false; }
void streamturn_abandon_all(void) {}

// Clearing the stream caches at shutdown, reset or update: there are none.
void podcastcache_clear_on_exit(void) {}
void qobuzcache_clear_on_exit(void) {}
void tidalcache_clear_on_exit(void) {}

// Favourites and playlists on the streaming accounts: none exist, so the
// playlist page offers only the card's own playlists.
bool qobuzsync_is_favorite(long track_id) { (void)track_id; return false; }
bool tidalsync_is_favorite(long track_id) { (void)track_id; return false; }
void qobuzsync_favorite_toggle(long track_id, bool want, qobuzsync_done_cb done, void *user) {
	(void)track_id; (void)want; (void)done; (void)user;
}
void tidalsync_favorite_toggle(long track_id, bool want, tidalsync_done_cb done, void *user) {
	(void)track_id; (void)want; (void)done; (void)user;
}
void qobuzsync_favorites_refresh(void (*done)(void)) { (void)done; }
void tidalsync_favorites_refresh(void (*done)(void)) { (void)done; }
bool qobuzsync_playlists_known(void) { return false; }
bool tidalsync_playlists_known(void) { return false; }
void qobuzsync_playlists_refresh(void (*done)(void)) { (void)done; }
void tidalsync_playlists_refresh(void (*done)(void)) { (void)done; }
int qobuzsync_playlists(qobuz_playlist_t *out, int max) { (void)out; (void)max; return 0; }
int tidalsync_playlists(tidal_playlist_t *out, int max) { (void)out; (void)max; return 0; }
void qobuzsync_playlist_add(long playlist_id, long track_id, qobuzsync_done_cb done, void *user) {
	(void)playlist_id; (void)track_id; (void)done; (void)user;
}
void tidalsync_playlist_add(const char *playlist_id, long track_id, tidalsync_done_cb done, void *user) {
	(void)playlist_id; (void)track_id; (void)done; (void)user;
}
void qobuzsync_playlist_create_with(const char *name, long track_id, qobuzsync_done_cb done, void *user) {
	(void)name; (void)track_id; (void)done; (void)user;
}
void tidalsync_playlist_create_with(const char *name, long track_id, tidalsync_done_cb done, void *user) {
	(void)name; (void)track_id; (void)done; (void)user;
}

// --- Network: Wi-Fi --------------------------------------------------------
//
// No radio to bring up. "Not available" is the answer the player already gives
// on a unit whose Wi-Fi chip is missing, so every page and button that depends
// on Wi-Fi takes that path: hidden, or dimmed with nothing to switch.

void wifi_init(void) {}
bool wifi_available(void) { return false; }
bool wifi_get_enabled(void) { return false; }
bool wifi_busy(void) { return false; }
bool wifi_scan_running(void) { return false; }
void wifi_set_enabled(bool on) { (void)on; }
void wifi_set_enabled_transient(bool on) { (void)on; }
// All zero: WIFI_STATE_OFF, no network name, no address.
void wifi_get_status(wifi_status_t *out) {
	if (out) {
		*out = (wifi_status_t){0};
	}
}

// --- Network: services that ride on Wi-Fi -----------------------------------
//
// AirPlay, DLNA, SonixLink and the Wi-Fi transfer page: never available, never
// on, never running, so the top bar shows none of them, the power code never
// waits for them and the player never hands its transport to them.

bool airplay_available(void) { return false; }
bool airplay_get_enabled(void) { return false; }
bool airplay_running(void) { return false; }
void airplay_set_enabled(bool on) { (void)on; }
// All zero: nothing is being played over AirPlay.
void airplay_get_state(airplay_state_t *out) {
	if (out) {
		*out = (airplay_state_t){0};
	}
}

bool dlna_available(void) { return false; }
bool dlna_get_enabled(void) { return false; }
bool dlna_running(void) { return false; }
void dlna_set_enabled(bool on) { (void)on; }
void dlna_set_root(const char *sd_root) { (void)sd_root; }
void dlna_clear_on_exit(void) {}
// Whether a file, or the transport, belongs to a DLNA controller: never.
bool dlna_owns_path(const char *path) { (void)path; return false; }
bool dlna_owns_playback(void) { return false; }
// Only called while dlna_owns_playback() says yes, which it never does.
void dlna_notify_finished(void) {}
void dlna_request_next(void) {}
void dlna_request_prev(void) {}

void sonixlink_init(void) {}
bool sonixlink_get_enabled(void) { return false; }
bool sonixlink_is_connected(void) { return false; }
void sonixlink_set_enabled(bool on) { (void)on; }
void sonixlink_set_db_path(const char *path) { (void)path; }
void sonixlink_set_thumbs_path(const char *path) { (void)path; }
// Asked by bluetooth.c for every paired device: is this the SonixLink phone,
// whose link is data and not audio? Never: every paired device is treated as
// audio, which is what it is without SonixLink.
bool sonixlink_bt_is_peer(const char *mac) { (void)mac; return false; }

bool wifitransfer_available(void) { return false; }
bool wifitransfer_get_enabled(void) { return false; }
bool wifitransfer_running(void) { return false; }

// --- Network: HTTPS and the transfer page's CGI ------------------------------

// main.c tells TLS where the card's certificates are; there is no TLS.
void tls_set_card_root(const char *sd_root) { (void)sd_root; }
bool tls_available(void) { return false; }

// thttpd (the Wi-Fi transfer server) started this same binary as its CGI
// program. Without the server that never happens, so main() always runs the
// player.
bool webcgi_should_run(int argc, char **argv) { (void)argc; (void)argv; return false; }
int webcgi_main(void) { return 1; }

// --- Network: update over the internet --------------------------------------
//
// The update card offers only "From SD card" in the slim build (fwupdate.c), so
// none of these is reached from the screen; they keep the rest of that file
// linking. ota_busy() is asked by the power code: never busy.

bool ota_busy(void) { return false; }
bool ota_check_start(void) { return false; }
bool ota_download_start(void) { return false; }
void ota_cancel(void) {}
void ota_acknowledge(void) {}
ota_state_t ota_state(void) { return OTA_IDLE; }
ota_result_t ota_result(void) { return OTA_NO_NETWORK; }
const char *ota_installed_version(void) { return ""; }
void ota_progress(long *done, long *total) {
	if (done) {
		*done = 0;
	}
	if (total) {
		*total = 0;
	}
}
// An empty release, never NULL: fwupdate.c reads its fields without checking.
const ota_release_t *ota_release(void) {
	static const ota_release_t none = {0};
	return &none;
}

#endif // SONIX_SLIM
