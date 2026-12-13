# Sonix Player

> [!Note]
> Huge thanks for Jepl4r/M4ttia for being the one to start this project!

A replacement player for the **HiBy R3 Pro II** and the **HiBy R1**, written on
LVGL.

Everything it can do is in **[FEATURES.md](FEATURES.md)**.

## Install

1. Download the firmware for your player from the
   **[latest release](https://github.com/Tartarus6/sonix-player/releases/latest)**:
   `r3proii.upt` for the R3 Pro II, `r1.upt` for the R1. **Never the other
   one**: the update does not check which player it is given.
2. Charge the player **above 30%**.
3. Copy the `.upt` file to the **root of the microSD card** and put the card
   in the player.
4. Start the update:
   - **from the stock firmware** - use its firmware update from the microSD
     card.
   - **from Sonix Player** - Settings > System > Update firmware > From SD
     card.
5. Let it flash: it says "Upgrading...", then "Succeeded", and reboots by
   itself.

Once Sonix Player is installed, later versions can be installed straight from
the player: Settings > System > Update firmware > Via internet downloads the
right file from the latest release by itself.

> **Going back to the stock firmware:** flash the original firmware from
> HiBy's website the same way.

---

## Supported players

One binary runs on both. It reads which player it is on from
`system-info.json` at startup, and the firmware packer writes a different one
into each image.

| | HiBy R3 Pro II | HiBy R1 |
|---|---|---|
| panel | 480x720 | 480x800 |
| DAC | two Cirrus Logic CS43198 | one Cirrus Logic CS43131 |
| headphone outputs | 3.5 mm, 4.4 mm balanced | 3.5 mm |
| DAC controls | digital filters, DRE, NOS | digital filters, NOS |
| touch | Goodix gt9xx, open-source driver, five fingers | Hynitron CST8xx, open-source driver, two fingers |
| charger | MP2731 | the AXP2101 PMIC |
| kernel | custom 4.4.94, see [hiby-custom-kernel](https://github.com/Tartarus6/hiby-custom-kernel) | the same |
| double tap to wake | yes | no |
| buttons | volume on the left flank, playback on the right | all on the right flank, one skip key |
| firmware image | `r3proii.upt` | `r1.upt` |

Each player only looks for its own image, and never offers the other's: the
recovery system does not check what it is given.

There are two builds from one tree:

| | binary | runs on |
|---|---|---|
| **host** | `sonix_player_host` | your PC, in an SDL window |
| **target** | `sonix_player` | the device |

---

## Building for the host

The simulator draws the real interface in an SDL window, using the same source
as the device. Most work happens here.

### What you need

Compiler, make, git, and four libraries.

**Fedora**

```bash
sudo dnf install gcc gcc-c++ make git pkgconf-pkg-config \
                 SDL2-devel freetype-devel opusfile-devel \
                 wavpack-devel alsa-lib-devel
```

**Debian / Ubuntu**

```bash
sudo apt install build-essential git pkg-config \
                 libsdl2-dev libfreetype-dev libopusfile-dev \
                 libwavpack-dev libasound2-dev
```

**Arch**

```bash
sudo pacman -S base-devel git sdl2 freetype2 opusfile wavpack alsa-lib
```

`opusfile` pulls in `opus` and `libogg` by itself.

### Build

```bash
make host -j$(nproc)
```

### Resources

The player reads its language files, its streaming keys and some of its gui assets
from a resource tree:

```
sonix_player_host
usr/
└── resource/
    └── sonix/
        ├── language/                    the 12 .ini files
        ├── components/
        │   ├── streaming-keys.bin       Tidal / Qobuz / Podcast Index / Last.fm keys, sealed - see "Streaming keys" below.
        │   └── system-info.json         its device-name picks the player the simulator plays
        ├── fonts/                       the interface faces, and ebook/ with Bookerly for the EPUB reader
        └── gui/                         some of the .png assets the UI loads at runtime - the rest are inside the binary.
```

The easiest way to get one is to copy `usr/resource/` out of
`sonix-packer/assets/R3PII/` or `sonix-packer/assets/R1/` into `usr/resource/`
next to `sonix_player_host`: the language files, the fonts, the images and the
`system-info.json` of that player come with it.

Without the language files the interface draws raw tags instead of words, and says so on the first line of the log. Without `streaming-keys.bin` everything works except Tidal, Qobuz, Podcast Index, and Last.fm. The simulator also reads a plain `streaming-keys.ini` in the same folder.

Fonts are looked for in `usr/resource/sonix/fonts` first and fall back to
`assets/fonts` in the repo, so a tree without a resource folder still has text.

### Run

```bash
./sonix_player_host
```

The window is the panel of the player named in `system-info.json`: 480x720 for
the R3 Pro II, 480x800 for the R1, and 480x720 when the file is missing. The
mouse is the finger, and dragging scrolls.

`SONIX_PANEL=480x800` opens the window at a given size whatever the file says.
The rest of the model (buttons, DAC, update file) still follows the file.

The folder that stands in for the memory card is the **documents folder**,
found from the desktop's own XDG setting. Point it elsewhere with:

```bash
SONIX_SD_ROOT=/path/to/a/card ./sonix_player_host
```

Music goes in there, and so does everything the player writes: the index, the
cover cache, the playlists.

### Keyboard

The device's buttons are on the keyboard:

| key | R3 Pro II | R1 |
|---|---|---|
| `p` | power — a tap toggles the screen, held opens the power menu | same |
| `u` | volume up | same |
| `i` | volume down | same |
| `b` | previous track | the skip key: next track |
| `n` | play / pause | same |
| `m` | next track | previous track (no such key on the R1) |


### Other environment variables

| variable | what it does |
|---|---|
| `SONIX_SD_ROOT` | the folder standing in for the card |
| `SONIX_PANEL` | the window size, e.g. `480x800` |
| `SONIX_CONFIG` | where the settings file lives |
| `SONIX_EBOOK_CONFIG` | the ebook reader's own settings file |
| `SONIX_LANG_DIR` | the language directory, instead of the resource tree |
| `SONIX_LOG` | write the log to a file |
| `SONIX_BATTERY_CAPACITY`, `SONIX_BATTERY_STATUS` | two files to fake a battery |
| `SONIX_NO_MOUNT`, `SONIX_NO_SYSSERVER` | leave the host's own system alone |
| `SONIX_GBDB_DIR` | where the Game Boy ROM databases are read from |
| `SONIX_AIRPODS_FAKE` | a pair of AirPods to show without any Bluetooth: model, three battery levels and the noise mode |


## Building for the device

### What you need

The host requirements above, plus `wget`, `texinfo`, `bison`, `flex` and about
2 GB of disk: the first target build compiles a MIPS cross toolchain from
source.

### Build

```bash
make target -j$(nproc)
```

The first run takes a while and does four things by itself:

1. builds the Rockbox MIPS toolchain into `rockbox-toolchain/`
2. downloads and cross-builds FreeType, static, into `freetype-target/`
3. downloads and cross-builds libogg, libopus, opusfile and libwavpack, static,
   into `audio-target/`
4. compiles and links `sonix_player`, and builds `sonix_launch` (see below)

Steps 1 to 3 happen once. Later builds go straight to step 4.

Everything the device does not already carry is linked statically, so the
result is one file to copy across with nothing to install beside it. The same
file goes into both images.

### Building in GitHub Actions (this fork)

This fork builds the device binaries on GitHub's machines with
`.github/workflows/build-target.yml`, so a Mac needs no cross toolchain. It runs
on every push to a `custom/**` branch that touches `sonix-player/`. To run it
yourself, use the "Run workflow" button on the Actions tab, or:

```bash
gh workflow run build-target.yml --repo justin-day-pursuit/sonix-player --ref custom/slim-harmonic
```

The first run builds the toolchain (about an hour) and caches it. Later runs
take minutes. Each run attaches `sonix_player`, `sonix_launch` and
`sonix_player_debug` as a download:

```bash
gh run download --repo justin-day-pursuit/sonix-player <run-id>
```

To try the build on the device, put `sonix_player` on the root of a FAT32
microSD card and turn on Developer options > Run dev build from microSD (to
reveal Developer options, tap Settings > System > About > Build number five
times). The `.upt` is still packed locally with `sonix-packer/`.

**Is the dev build the one running?** Settings > System > About shows
`dev <commit>` as the Build number when the player was started from the card,
and the firmware's own stamp when it is the installed player. The commit is the
one the binary was built from, so two test builds can be told apart.

### The slim build (this fork)

This fork builds a smaller, offline player by default (`SONIX_SLIM=1` in
`sonix-player/Makefile`). Left out so far:

| feature | what goes |
|---|---|
| Games | Gearboy (Game Boy emulator, the only C++ in the player) and Flappy Bird; their tiles on the More page |
| Ebook reader | the reader and its More tile |
| Lyrics download | the LRCLIB search; lyrics in an `.lrc` beside the file still show |
| Scrobbling | Last.fm and ListenBrainz, and their rows in Settings > Music; play counts are still kept |
| Streaming | Tidal, Qobuz, internet radio and podcasts: the Streaming tile on the main menu, and their entries in the track menu and playlists |
| AirPlay, SonixLink | both services, their tiles on the Wireless page and their quick-panel buttons |

Wi-Fi stays, with DLNA, Wi-Fi transfer, the update over the internet, AutoEq
downloads and the automatic clock. Two things are lighter than upstream:

- **The Wi-Fi worker runs only while Wi-Fi is on.** It starts when Wi-Fi is
  switched on (or a scan or connect is asked for) and ends once Wi-Fi is off
  and nothing is queued, so with Wi-Fi off there is no Wi-Fi thread at all.
  Upstream starts it at boot and keeps it, asleep, for good.
- **OpenSSL is loaded on the first https request** (an update check, an AutoEq
  download) instead of at boot, where upstream warmed it up for the radio.

Their source stays in the tree unchanged, so upstream changes still merge
cleanly. The Makefile leaves the files out (`SLIM_EXCLUDE`),
`src/system/core/slim_stubs.c` answers the few questions the rest of the player
still asks them, and the menu entries are wrapped in `#if !SONIX_SLIM`.
`make target SONIX_SLIM=0` builds the full upstream player.

### Added in this fork

**Harmonic Controller** (Settings > Music > Effects > Harmonic). HiBy's own
even-harmonic effect, which the stock R1 firmware carries but never shows,
rewritten in C (`src/system/audio/harmonic.c`) at the strength the
[Hiby-R1-Mod](https://github.com/justin-day-pursuit/Hiby-R1-Mod) settled on:
the negative half of the waveform is scaled by `(1024 - level) / 1024`, level
0 to 255, which adds mostly 2nd harmonic -- about 1.4 % at 64, 2.8 % at 128,
6 % at 255 (the page shows the figure). A ~3 Hz DC blocker follows it, because
turning one half down shifts the waveform's average with the music's loudness,
and the R1 drives headphones directly. It runs last in the chain, never in
bit-perfect mode or on DSD, and is saved as `[harmonic] enabled` and `level`.

**Sound profiles** (Settings > Music > Sound profiles). A profile is every
setting that shapes the sound, saved under a name: graphic EQ, PEQ, MSEB,
soundfield, crossfeed, mono, balance, Harmonic and the DAC filter. Volume and
gain are left out on purpose, since the player already keeps a volume per
output. The page shows what the sound is playing through, which profile is in
use, and whether it has been changed since it was saved (with Save and Revert).
Every profile has its own page to use it, give it to the current output, save
the current sound into it, change its hearing-correction strength, run the
setup again or delete it.

**Guided setup**, in the spirit of Soundcore's HearID. In a few minutes it
builds a profile for the listener and the device they are using. Its numbers
come from a literature review, kept in
[`docs/sound-tuning-research.md`](docs/sound-tuning-research.md), which says
which values are backed by a study and which are judgement calls.

1. It detects the output and asks what kind of device it is (earbuds,
   headphones, or speaker/amplifier).
2. The listener sets their usual volume on a song they know.
3. An optional hearing check (headphones and earbuds only, about three
   minutes). The tones bypass every effect (`tonegen.c`).
   - **Warm-up:** a few clear beeps measure how quickly the listener taps, so
     each tap is credited to the beep it answers.
   - **Each pitch, 250 Hz to 8 kHz, each ear:** soft pulsed beeps rise in one
     coarse pass, then three fine 2.5 dB passes combined by their median. One
     more pass runs if they spread over 10 dB, and the pitch is left out if
     they still disagree.
   - **Guessing:** the gaps between beeps are random, and silent "catch" slots
     reveal guessing; a tap in silence restarts the pass.
   - **Volume:** a change of volume restarts the check.
4. Listening choices on the listener's own music: blind A/B ("Option 1" or
   "Option 2", the sides picked at random), in this order:
   - bass (3 dB steps, -3 to +9 dB);
   - treble (3 dB, -6 to +3 dB);
   - warmth (a gentle tilt: fuller low-mids, slightly softer top);
   - space: off or the two classic crossfeed tunings on headphones, slightly
     wider stereo on speakers;
   - vocals (3 dB around 3 kHz, skippable).

   How the questions run:
   - Each choice climbs while the bigger change keeps winning. A first "can't
     tell" is retried at twice the step.
   - The deciding question is repeated with the sides swapped. If the answer
     changes, the smaller change is kept.
   - Both options of every pair play at matched loudness. The equaliser
     normally turns itself down by its biggest boost, which would make the
     boosted option quieter. During the A/B the setup holds that trim instead
     (`eq_hold_pregain`): both options share one clip guard, and the louder one
     is turned down to the quieter.
5. Review: the curve, the choices in decibels, a 0-150 % strength slider for
   the hearing correction, an opt-in balance suggestion, a name, and "use
   automatically for this output".

How the hearing results become EQ (`src/system/audio/soundtune.c`):

- **Reference:** results are compared with the free-field threshold curve and
  with the listener's own 500 Hz-2 kHz median, so the headphones' loudness and
  the volume cancel out.
- **Dead-band:** differences under 10 dB (15 dB at 250 Hz and 8 kHz) are
  treated as measurement noise.
- **Boost:** about a third of the remainder (`0.3 x`, after NAL-R's 0.31 and
  music-listening studies), capped at +3 dB at 250 Hz, +4 at 500 Hz and +6 dB
  from 1 to 8 kHz. Nothing is ever cut.
- **Room noise:** a 250 Hz result far worse than 500 Hz is treated as room
  noise and ignored.
- **Balance:** suggested only for a consistent left/right difference of 10 dB
  or more, at 17 % of it (3 dB at most), and applied only if the listener
  turns it on.
- **Combined limit:** hearing correction and taste together lift a band by
  9 dB at most.

The results describe this pair of headphones on these ears, so they belong
with the profile for that output. The engine EQ is stereo-linked, so the curve
is the average of both ears. This is a listening aid, not a medical hearing
test. The Harmonic Controller is no longer one of the choices (warmth is now
a tilt) and stays where the listener set it. To test the arithmetic on a
computer:

```bash
cc -I sonix-player -o /tmp/test-soundtune tools/test-soundtune.c sonix-player/src/system/audio/soundtune.c -lm && /tmp/test-soundtune
```

**Automatic switching by output.** Each output can have its own profile. Every
Bluetooth device is told apart by its address and every USB DAC by its name.
The headphone socket, line out, and a fallback for any other output each get
one entry; the socket cannot tell one pair of headphones from another. When the
output changes, the player applies that output's profile and shows a short
notice. Edits made while a profile is in use are saved into it before the next
one takes over. The first time a new Bluetooth device or USB DAC plays, the
player offers to set up a profile for it. Automatic switching can be turned off
on the page. Where things are kept:

```text
<card>/.local/profiles/<name>.profile   one plain-text file per profile
<card>/.local/profiles/routes.ini       which output uses which profile
device_config.ini [profiles]            active = <name>, auto_switch = 1
```

**Effects on Bluetooth receiver audio.** Music sent from a phone to the R1
(Bluetooth receiver) now goes through the same effects as a file on the card,
in the same order: equaliser with PEQ and MSEB, soundfield, crossfeed, mono,
balance, Harmonic. Bit-perfect mode skips them.

**Bluetooth receiver tuned for music, not video.** Upstream keeps the
receiver's two buffers short (80 and 120 ms) so a video on the phone stays in
sync. This fork is music-only, so they default to 300 ms (bluealsa's side) and
600 ms (the DAC's side): enough to play through the 100-200 ms stalls a busy
phone or Wi-Fi on the shared Broadcom radio can cause, and to stretch the drift
between the phone's clock and the R1's from a click about every 40 minutes to
one about every 3 hours. The cost is about 0.9 s between phone and ear, which
only shows as a pause or skip on the phone taking that long. Both are settings
in the player's config file:

```ini
[bluetooth]
receiver_capture_ms = 300
receiver_output_ms = 600
```

### The ABI check

The link is followed by a `readelf` pass that fails the build if the binary
asks for a glibc symbol newer than 2.22, the version both players carry.

This is not decoration. A binary that asks for a newer symbol links without a
word and then refuses to start, and the device reboots as soon as the player
exits - so the only symptom on the device is a boot loop.

### sonix_launch

A 2 KB static binary with no libc (`launcher/sonix_launch.c`). The launcher
script execs it, and it runs the player as its child and does `sleep 1; reboot`
when the player exits - what the rest of the script would do, without a shell
sitting in memory for the whole session.

### Persistent dev build from microSD

The purpose is for speeding up development, by avoiding the need to constantly
repack and reinstall firmwares in order to test each change (while allowing
the change to persist past reboots).

With the switch on, every boot mounts the card, copies that file to
`/tmp/sonix_player`, unmounts the card, and runs the copy through
`sonix_launch` instead of the firmware binary. A patched build stays in place
across reboots, and a completely custom one can be tried without flashing.

#### To enable it:
Unlock Developer options first (in About, tap **Build number** five times).
Then switch on **Run dev build from microSD** in Settings > Developer options.
The switch creates the flag file `/usr/data/copy-from-sd0`; switching it off
removes the file. Copy a binary to the root of a FAT32 microSD card named
`sonix_player` and reboot.

With the switch off, the card is not mounted at all. With no `sonix_player`
file on the card, the firmware binary runs as usual. Switching the setting off
reverts back to the installed `sonix_player`; turning Developer options off
disarms the override as well, even if the flag file is still present. Youg can
also remove or rename the file to revert - no reflash and no recovery mode
needed.

Any binary named `sonix_player` at the root of the SD card is accepted; nothing
inspects its size or format. If one fails to run, remove the file from the card
and the device boots normally again. Works on both the R1 and the R3 Pro II.


## Creating the firmware image

The packer looks only next to itself:

```
sonix-packer/
├── sonix_firmware_packer.sh
├── r3proii_original.upt     the stock firmware of the R3 Pro II, from HiBy
├── r1_original.upt          the stock firmware of the R1, from HiBy
├── sonix_player             the binary from `make target`
├── sonix_launch             also from `make target`; optional
├── kernel/                  xImage-R3PII and xImage-R1; optional
└── assets/
    ├── R3PII/               the overlay for the R3 Pro II
    └── R1/                  the overlay for the R1
```

It builds one image for each stock firmware it finds. With only one of the two
`.upt` files next to it, it builds that player's image and says it skipped the
other.

Each model has a complete overlay of its own and nothing is shared.

An overlay mirrors the rootfs from its root, so a file goes to the path it has
inside the folder. That is how the resource tree gets installed:

```
assets/R3PII/                           (and assets/R1/, the same shape)
├── etc/
│   ├── boot-logo/                   the default boot logo at the panel's size, one per theme and accent colour
│   ├── init.d/                      the changed start scripts: boot logo, zram, the user data partition, Wi-Fi, Bluetooth
│   ├── dbus-1/                      sonix-player.conf, the D-Bus policy that lets the player talk to the Bluetooth stack
│   └── ssl/                         cert.pem, the certificate list for HTTPS
├── usr/
│   ├── bin/                         bluealsa, ntfs-3g, thttpd, wlbt-wifi, the launcher script and the Wi-Fi and AirPlay scripts
│   ├── lib/                         the bluealsa ALSA plugin, and OpenSSL, libupnp, libsndfile and fdk-aac (see "System libraries" below)
│   └── resource/
│       └── sonix/
│           ├── language/            the 12 .ini files
│           ├── components/
│           │   ├── streaming-keys.bin   Tidal / Qobuz / Podcast Index / Last.fm keys, sealed - see "Streaming keys" below.
│           │   ├── system-info.json     required: names the player, and the packer writes to it
│           │   └── GB*-Database.dat     the Game Boy ROM databases
│           ├── fonts/               default.otf, bold.otf, then japanese, korean, thai, arabic and hebrew .otf, each with a -bold;
│           │                        ebook/ holds Bookerly for the EPUB reader
│           └── gui/                 some of the .png assets the UI loads at runtime (Flappy Bird, the remap pictures,
│                                    the donation QR codes) - the rest are inside the binary.
└── module_driver/                   the open-source modules and the changed load scripts
```

`system-info.json` has to be there, and its `device-name` has to be the model
the folder is for: `HiBy R3 Pro II` in `R3PII/`, `HiBy R1` in `R1/`. The packer
checks it, writes the build stamp into the `build_version` key, and stops if
either is wrong. An image carrying the other player's name would offer that
player's update to a device that cannot survive it.

### Streaming keys

Tidal, Qobuz, Podcast Index and Last.fm need application keys, and they are
not in this repository: you must provide your own. For Last.fm, get an API
account from last.fm/api and sign in from Music settings by scanning the QR
code shown on the player with your phone, then press Done on the player; only
the session key is kept on the device. They go into the image sealed, so that
unpacking it does not hand them out as a text file.

The Sonix release `.upt` files *do* include these keys built in. You only need
to provide your own if you're building it yourself.

1. Copy `sonix-player/streaming-keys.ini.example` to
   `sonix-player/streaming-keys.ini` and fill it in.
2. Seal it into both assets trees:
   ```bash
   cd sonix-player
   python3 tools/seal_streamkeys.py seal
   ```
   The first run creates `streaming-keys.key`, the key that seals them. Keep
   it: every later `seal` reuses it.
3. Build the player (`make target`). The Makefile compiles the key into it, so
   only this build opens the `streaming-keys.bin` sealed with it. A new key
   means a new build.

`streaming-keys.ini`, `streaming-keys.key` and `streaming-keys.bin` are all
ignored by git. The packer leaves out a `streaming-keys.ini` found in the
assets and says so. `python3 tools/seal_streamkeys.py open <file>` prints what
a `.bin` holds.

This keeps the keys out of plain sight, not out of reach: the key is inside
`sonix_player`, and whoever takes the binary apart can get them back.

### What it needs installed

```bash
# Debian / Ubuntu
sudo apt install p7zip-full squashfs-tools genisoimage

# Fedora
sudo dnf install p7zip squashfs-tools genisoimage
```

perl as well, which macOS and most Linux systems already have: it reads the
stock `sa_sound_hbc3000.ko` (see step 5).

### Build


First, to set up, you'll want to copy over the `sonix_player` and
`sonix_launcher` binaries from the `sonix-player/` directory into the 
`sonix-packer/` directory. That means the packer script will see them and
package them into the firmware it will build.

To build the Sonix firmware, make sure you're in the `sonix-packer/` directory.

```bash
./sonix_firmware_packer.sh
```
- `--strip-debug-tools` also takes out the stock debugging tools nothing in the
image uses (strace, the Bluetooth test tools, the D-Bus, GLib and ALSA command
line tools, the flash and UBI maintenance tools and the libraries only they
link): about 4.5 MB on each model, at the cost of those tools over adb. The
list, and what is kept and why, is `STOCK_DEBUG_TOOLS` in the script. Off by
default.

It runs through without asking anything, once for each model:

1. unpacks the `.upt`, joins the rootfs chunks and extracts the squashfs
2. deletes `usr/bin/hiby_player` and installs `usr/bin/sonix_player`
3. renames `hiby_player.sh` to `sonix_player.sh` and rewrites the name inside it
4. points `etc/init.d/S92_03_start_music_player` at the new launcher script
5. for the R3 Pro II, copies the HBC3000's FPGA configuration out of the stock
   `sa_sound_hbc3000.ko` into `lib/firmware/hbc3000.fw`, where the open module
   loads it from (it is HiBy's, so it is not in the assets); then copies
   `assets/<model>/` over the rootfs and installs
   `usr/bin/sonix_launch` and has the launcher script exec it (skipped with a warning
   if it is not there). Before the copy, a library in `assets/<model>/usr/lib`
   takes the place of the stock one: the stock versioned file it replaces goes
   (`libupnp.so.6.3.4` for `libupnp.so.6`, and so on), the symlinks to it are
   pointed at the new file, and the stock `libntfs-3g` goes, which the new
   `ntfs-3g` has linked in. The stock Wi-Fi driver (`cywdhd`) goes too, once
   `brcmfmac` and `bcm_wlbt_power` are there to replace it
6. deletes the stock interface's own resources - `litegui`, `layout`, `str`,
   `fonts`.
7. checks the `device-name` in `system-info.json` and writes the build stamp
   into it
8. repacks the squashfs, splits it into 512 KB chunks and rebuilds the md5
   chain the recovery kernel checks
9. writes `r3proii.upt` or `r1.upt`

With `kernel/xImage-R3PII` or `kernel/xImage-R1` present, that kernel replaces
the stock one: it may not be bigger than the stock kernel, and its size and md5
go into `ota_update.in`. Without it the stock kernel is carried across
untouched, size and md5 copied from the original rather than recomputed. The
kernels in `kernel/` are built from
[hiby-custom-kernel](https://github.com/Tartarus6/hiby-custom-kernel), and the
modules in `assets/<model>/module_driver/` are built against them.

Most of those modules are open-source replacements for HiBy's closed ones,
from the same kit: same file names and parameters, so the stock `.sh` that
loads each one stays. A module that is not in `module_driver/` is HiBy's own,
carried across from the stock firmware.

| | R3 Pro II | R1 |
|---|---|---|
| sound card | `x1600_hiby_r3proii_sound_card.ko` | `x1600_hiby_r1_sound_card.ko` |
| DAC | `codec_cs43198_dual.ko` | `codec_cs43131.ko` |
| panel, touch | `lcd_st7701_sbtc033001.ko`, `gt9xx_touch.ko` (five fingers) | `lcd_lg35583.ko`, `cst8xx_touch.ko` (two fingers) |
| keys | `keyboard_adc.ko` | `keyboard_adc_multifunc.ko` |
| LEDs | `leds_sgm31324_add.ko` | `leds_pwm_add.ko` |
| Type-C | `fusb302b_add.ko` | `tcs1421_add.ko` |
| charger | `mp2731.ko`, which also wakes the player from standby when the cable goes in or out, and keeps the charge limit itself | the PMIC, `axp2101.ko`: the player writes the charge limit into it directly |
| board | `gpio_aw95016_add.ko`, `sau.ko`, `sa_sound_hbc3000.ko` (the HBC3000 FPGA; its configuration comes from the stock firmware, see step 5 above) | |
| on both | `cw2015.ko` (fuel gauge), `soc_efuse.ko`, `soc_adc.ko`, `rmem_manager.ko`, `i2c_gpio_add.ko` (the DAC's I2C bus), `keyboard_gpio_add.ko` (power and track keys), `sa_sound_switch.ko`, `sa_earpods_adc.ko`, `pwm_backlight.ko`, `soc_utils.ko`, `sa_config_module.ko`, `utils.ko` (the helpers the other modules link against), `soc_gpio.ko` (`/dev/gpio`), `sa_hgl_dma.ko` (`/dev/sa_hgl_dma`), `soc_aic.ko` (the I2S controller), `soc_pwm.ko` (the PWM controller), `soc_i2c.ko` (the I2C controllers), `soc_fb.ko` (the LCD controller, `/dev/fb0`), `soc_msc.ko` (the MMC/SD controllers: the microSD slot and the Wi-Fi chip's SDIO), `axp2101.ko` (the PMIC: regulators and power off) | the same |
| Wi-Fi | `brcmfmac.ko`, `brcmutil.ko` and `bcm_wlbt_power.ko` in place of `cywdhd.ko` | the same |

### System libraries

`assets/<model>/usr/lib` and `usr/bin` carry newer builds of libraries and
programs the stock firmware has, the same files in both models:

| | stock | assets |
|---|---|---|
| `libssl.so.1.1`, `libcrypto.so.1.1` | OpenSSL 1.1.1f | 1.1.1w |
| `libupnp.so.6`, `libixml.so.2`, `libthreadutil.so.6` | pupnp 1.6.21 | 1.6.25 |
| `libsndfile.so.1` | 1.0.28 | 1.2.2 |
| `libfdk-aac.so.2` | 2.0.1 | 2.0.3 |
| `ntfs-3g` | 2015.3.14 | 2022.10.3, with libntfs-3g linked in |
| `thttpd` | 2.27 | 2.29 |

The sonames, paths and build options are the stock ones, so the stock
programs that use them (`wpa_supplicant`, `ntpd`, `curl`, `adbd`, `dmrd`,
`shairport`, `bluealsa`) load them unchanged. They are built by
`tools/system-libs/build.sh` from the upstream sources, against the device's
own glibc 2.22 taken from a stock rootfs, and checked with
`tools/system-libs/abicheck.py`:

```bash
# Ubuntu 24.04, or docker run -it -v "$PWD":/w ubuntu:24.04
apt install gcc-9-mipsel-linux-gnu binutils-mipsel-linux-gnu libc6-dev-mipsel-cross \
    autoconf automake libtool pkg-config make git perl python3-pyelftools zlib1g-dev
tools/system-libs/build.sh <extracted stock rootfs> out
```

`out/usr/lib` and `out/usr/bin` then go into `assets/R3PII/` and `assets/R1/`.

### Patches

They go in **before** the repack, and the easiest way is through
the overlay - any other file need to be in the respective folder mirroring the rootfs structure.

### Flashing

1. Copy the image for your player to the **root of the microSD card**:
   `r3proii.upt` for the R3 Pro II, `r1.upt` for the R1. Never the other one.
2. Insert the SD card into the player.
3. Start the update:
   - **from the stock firmware** - use its firmware update from the microSD
     card.
   - **from Sonix Player** - Settings > System > Update firmware > From SD
     card. *Via internet* downloads the right image from the latest release by
     itself.
4. Let it flash - it will say "Upgrading..." then "Succeeded" and reboot by itself.

> It is recommended to **charge above 30%** first. 
**Recovery from a failed flash:** If something goes wrong, you can always restore by flashing the original stock firmware from HiBy's website using the same procedure.


## Generated files

A few files in the tree are produced by a script and committed, so an ordinary
build needs no Python at all. Re-run the script only when its input changes.

| generated | from | script |
|---|---|---|
| `src/gui/shell/icons.c`, `icons.h` | `assets/icons/*.svg`, `*.png` | `tools/svg_to_lvgl.py` |
| `src/system/net/webpage.h` | `web/index.html`, `web/icons`, `web/img` | `tools/web_to_c.py` |
| `src/system/device/tzrules.c` | the system's tzdata (`/usr/share/zoneinfo`) | `tools/tz_rules.py` |
| `ZAP_POINTS` in `src/system/device/chargescreen.c` | `assets/icons/zap-device-off.svg` | `tools/charge_zap.py` prints the table, to paste in |
| `src/system/input/jpdict_data.c`, `jpdict_data.h` | the default dictionary of `lv_ime_jp_lite.c` | `tools/gen_jpdict.py` |

```bash
pip install cairosvg pillow
python3 tools/svg_to_lvgl.py

python3 tools/web_to_c.py

python3 tools/tz_rules.py > src/system/device/tzrules.c

python3 tools/charge_zap.py

python3 tools/gen_jpdict.py path/to/lv_ime_jp_lite.c
```

The Japanese dictionary is the default one of `lv_ime_jp_lite.c`
(https://github.com/fukuen/lvgl, a fork of LVGL with the Japanese IME added), which
includes SKK-JISYO.S (https://github.com/skk-dev). The notices at the top of
`lv_ime_jp_lite.c`, which give both under the GNU General Public License version 3,
are copied into `jpdict_data.c` as they are, and the script records the exact
upstream there.


## Source code tree

```
sonix-player/
│
├── .github/                         the issue forms, and the workflow that checks bug reports for a log
│
├── sonix-packer/
│   ├── assets/
│   │   ├── R3PII/                   the R3 Pro II overlay
│   │   │   ├── etc/                 boot logos (480x720), start scripts, D-Bus policy, cert.pem
│   │   │   ├── module_driver/       the open-source modules, gt9xx_touch.ko among them; gt9xx_touch.sh for five fingers and leds_sgm31324_add.sh with 3 added LED registers
│   │   │   └── usr/                 bluealsa 4.3.1, resources required by Sonix Player
│   │   └── R1/                      the R1 overlay
│   │       ├── etc/                 boot logos (480x800), start scripts, D-Bus policy, cert.pem
│   │       ├── module_driver/       the open-source modules, cst8xx_touch.ko among them; cst8xx_touch.sh for two fingers
│   │       └── usr/                 bluealsa 4.3.1, resources required by Sonix Player
│   │                                
│   ├── kernel/                      xImage-R3PII and xImage-R1, from hiby-custom-kernel
│   └── sonix_firmware_packer.sh     
│
│
├── sonix-player/                    
│   ├── assets/                      
│   │   ├── gui/                     some of the .png assets the UI loads at runtime - the rest are inside the binary.
│   │   ├── fonts/                   the faces: default, bold, Japanese, etc.
│   │   └── icons/                   237 SVGs and PNGs, baked into src/gui/shell/icons.c
│   │   
│   │
│   ├── launcher/                    sonix_launch.c: runs the player, reboots when it exits
│   │
│   ├── rockboxdev/                  builds the MIPS cross toolchain, first `make target` only
│   │   ├── toolchain-patches/       three patches gcc and binutils needed on a modern host
│   │   └── rockboxdev.sh
│   │
│   ├── src/
│   │   ├── gb/                      Gearboy, upstream and untouched
│   │   │   ├── core/                78 files: the emulator itself
│   │   │   └── miniz/               reads a ROM straight out of a .zip
│   │   │
│   │   ├── gui/                     
│   │   │   ├── audio/               EQ, PEQ, AutoEq, MSEB, the DAC page and the metronome
│   │   │   ├── bluetooth/           pairing, codec, AirPods, receiver mode
│   │   │   ├── ebook/               EPUB reader: pages, shelf, bar, bookmarks, themes
│   │   │   ├── flappybird/          the game and its sounds
│   │   │   ├── fonts/               the lv_font_t objects FreeType fills in at startup
│   │   │   ├── gearboy/             game list, screen and button pad
│   │   │   ├── library/             browser, media lists, playlists, search, audiobooks, library scan,
│   │   │   │                        file manager, picture and text viewer
│   │   │   ├── nowplaying/          player screen, cover art, cover flow, waveform, queue, chapters,
│   │   │   │                        lyrics search
│   │   │   ├── settings/            18 files, one page each
│   │   │   ├── shell/               28 files: theme, screen switcher, status bar, control centre,
│   │   │   │                        keyboard, popups, toasts, settings rows, first start, icons.c
│   │   │   ├── streaming/           Tidal, Qobuz, podcast and radio pages, OPML import
│   │   │   └── wireless/            Wi-Fi, file transfer, AirPlay, DLNA, SonixLink
│   │   │
│   │   ├── system/                  
│   │   │   ├── audio/               ALSA, volume, filter chain, USB audio, headset
│   │   │   ├── bluetooth/           the whole stack, run by the player and not by the firmware
│   │   │   ├── core/                config, language, logging, paths, utils
│   │   │   ├── db/                  SQLite
│   │   │   ├── decode/              one file per format, plus the dispatcher and CUE handling
│   │   │   ├── device/              power, screen, buttons, USB, storage, ADB, firmware and online
│   │   │   │                        updates, LED, clock and time zones, boot logo, charging screen
│   │   │   ├── ebook/               EPUB parsing: zip, XML, XHTML, CSS, OPF, arenas
│   │   │   ├── gearboy/             the emulator's glue: input, ROM database, save states
│   │   │   ├── image/               JPEG and PNG decoder
│   │   │   ├── input/               key mapping, keyboard layouts, Japanese kana and kanji input
│   │   │   ├── lastfm/              last.fm scrobbling
│   │   │   ├── library/             index, tag reading, cover art, playlists, audiobooks, lyrics and
│   │   │   │                        LRCLIB, play counts
│   │   │   ├── listenbrainz/        ListenBrainz scrobbling
│   │   │   ├── net/                 HTTP, TLS, HLS, mDNS, transfer page
│   │   │   ├── playback/            queue, play history, device state, audiobooks, sleep timers
│   │   │   ├── remote/              AirPlay, DLNA, SonixLink
│   │   │   └── streaming/           Tidal, Qobuz, radio and podcast clients, downloads, OPML, caches
│   │   │
│   │   └── main.c                   entry point: display, input, and the startup order
│   │
│   ├── tools/                       generators, seal_streamkeys.py, the multitouch patches for the stock
│   │                                touch drivers, and system-libs/, the build of the system libraries
│   │                                in the assets
│   │
│   ├── web/                         Wi-Fi transfer page, source of src/system/net/webpage.h
│   │   ├── icons/                   26 Lucide glyphs, inlined as <symbol>
│   │   ├── img/                     favicon-web.png, logo-web.png
│   │   └── index.html               the template
│   │
│   ├── generate_compile_commands.py 
│   ├── lv_conf.h                    
│   └── Makefile                     
│
├── FEATURES.md                      
├── LICENSE                          
├── PATCHES.md                       
└── README.md
```



## Special thanks to:
[@Tartarus6](https://github.com/Tartarus6)

[@noisetta](https://github.com/noisetta)

[@endgame47](https://github.com/endgame47)

[@hkhrithik007](https://github.com/hkhrithik007)

and all the members of this fantastic community!!
