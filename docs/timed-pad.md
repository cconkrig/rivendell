# Timed PAD

This feature uses CyberComp tables independent of Rivendell's schema number.
Rivendell remains at schema 377. Run `sudo rddbmgr --modify` before starting
the updated applications; it creates `CYBERCOMP_VERSION` with one `DB` value
(3 after rotation, timed PAD and automatic segue fade), plus their data tables.
The command is idempotent. Back up the database
before deployment. Future upstream schema migrations can advance VERSION.DB
without consuming the CyberComp version number. Older upstream binaries ignore
the CyberComp tables and leave saved timed PAD lists in place.

## Editing a show

In RDLibrary, open an audio cart, select one cut, and choose **Timed PAD…**.
Check **Use timed PAD for this cut**, paste a list, and save:

```text
00:00:00=Bob Dylan;Like a Rolling Stone
00:06:13=Fleetwood Mac;Dreams
00:10:32=Donna Summer;I Feel Love
```

Each timestamp is measured from the original audio file start, including when
the cut has a nonzero start marker. Each entry remains active until the next
entry or playback ends. Before the first entry, and when the feature is disabled,
normal cart/cut PAD is used. Lists belong to cuts, so rotating cuts can contain
different shows. Disabled lists are retained for later editing.

**Load Text File…** reads UTF-8 text (including a BOM). Blank lines are ignored.
Times must increase and must precede the end of the audio. An empty artist is
allowed for announcements; a title is required. Artist and title are limited to
191 characters each. Use `\;` for a semicolon within a field and `\\` for a
literal backslash. Equals signs within a field need no escaping. Optional
milliseconds use `HH:MM:SS.mmm`, preserving render positions between seconds.

RDAirPlay log playback changes the outgoing `now` PAD artist and title without
changing the cart title, log, audio, or traffic history. Song-specific album,
year, label, publisher, composer, conductor, song ID, ISRC, ISCI and MusicBrainz
fields are cleared rather than attributed to the wrong song. The outgoing
cart/cut identity stays intact. `next` continues to describe the next log event.
These metadata entries do not create individual music-report records.

Playback start offsets and resumes select the active song. The cue timestamp
and duration describe the audible portion of that song, adjusted for the deck's
time scaling. Cue boundaries follow the existing playback position timer, not
sample-accurate audio callbacks. Edits made during playback take effect on the
next fresh playback. SoundPanel, RDPanel, and RDCartSlots are not timed PAD
sources in this initial implementation.

## Rendering a log

RDLogEdit's Render dialog has **Generate timed PAD**, initially checked:

* **File:** `Show.wav` or `Show.mp3` also writes `Show.txt` beside the audio.
  Existing text files require confirmation before replacement.
* **Cart/Cut:** the generated list is saved and enabled on the destination cut.

Times start at zero in the rendered audio, including selected-event exports.
They are collected during the audio render, including segue overlaps, STOP
handling and skipped events. Timed lists in source cuts are flattened into the
output timeline. PAD switches when the next rendered item starts. The same
shared renderer supplies this behavior; its API defaults to no timed PAD unless
the caller enables it. Other render front ends retain their existing behavior.

Text output is committed after audio succeeds. If text persistence fails, the
dialog reports that audio succeeded but metadata could not be saved. Replacing
a cut's audio clears its old timed list; copying an entire cut copies its list.
Ordinary audio imports/exports do not automatically import/export a companion
text file; use the timed PAD dialog to attach one.

## Local verification

`timed_pad_test` covers parsing, validation, escaping, timestamp boundaries,
seeking through a list, PAD field replacement and rendered-section rebasing.
The native library, RDLibrary, RDLogEdit, schema manager, and test harnesses
built with Qt 5.15.13 on Ubuntu 24.04 under WSL. Validation on 2026-10-25:

* 55 standalone parser, PAD projection, boundary, and render-section checks passed.
* 45 integration checks passed using a fresh `rivendell_test_*` database and
  socketpairs. These exercise persistence, same-cart updates, duplicate
  suppression, backward movement, resume, stop/restart, start markers, time
  scaling, fading decks, midnight rollover, companion output, and write errors.
* The original schema 378 migration was tested in October. It has been
  replaced by the separate CyberComp migration described above; see the
  current integration test results before deployment.
* The real renderer produced a 4.5-second PCM WAV from two loopback HTTP audio
  fixtures. PCM samples confirm the second item begins at 1.5 seconds, matching
  the companion file. The file also includes a nested timed cue at 1 second.
* Native Qt captures of the cart, timed editor, validation error, and both
  render destinations are in `docs/timed-pad-screens/`. These are actual widgets,
  not mockups.

Run `tests/run_timed_pad_standalone.sh SCREENSHOT_DIRECTORY` for standalone
checks. `tests/prepare_timed_pad_build.py BUILD_DIRECTORY` refreshes an already
configured disposable `/tmp/rivendell-timed-pad-*` Linux build, builds the
applications and harnesses, and runs the standalone test.
`tests/run_timed_pad_integration.py BUILD_DIRECTORY SCREENSHOT_DIRECTORY`
uses a private mount namespace for its rd.conf, a dedicated test database
account, and a loopback HTTP fixture; it requires local root and MariaDB.

Additional real-service qualification is recorded in
`docs/timed-pad-e2e/README.md`. The generated 90-minute show passed pause/resume,
partway starts, natural end, rendering, real audio reimport, and text-file reload
through the actual editor. All four complete audio versions had identical PCM
hashes; 14 real TCP PAD song updates matched recorded JACK output. The shipped
PyPAD file writer also received the expected changes. This run found and fixed
missing timezone offsets on timed song timestamps.

No station database, installed binaries, or live PAD destinations were changed.
An uninterrupted 90-minute playback soak and external on-air destination
qualification remain unverified.
