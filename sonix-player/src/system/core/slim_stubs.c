// Stand-ins for the features the slim build leaves out.
//
// The slim build (SONIX_SLIM=1, see the top of the Makefile) does not compile
// the games, the ebook reader, LRCLIB lyrics search or the Last.fm and
// ListenBrainz scrobblers. A few parts of the player that stay still ask those
// features a question -- "is a game running?", "does a scrobbler want the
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

#include "src/system/gearboy/gbdb.h"
#include "src/system/gearboy/gearboy.h"
#include "src/system/lastfm/lastfm.h"
#include "src/system/listenbrainz/listenbrainz.h"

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

#endif // SONIX_SLIM
