# Checkout versus deployed 4.5.0-cybercomp-5 — November 12, 2026

Historical snapshot: the later CyberComp table migration replaces the schema
378 implementation described below. The deployed revision-5 comparison remains
valid for its November 12 date.

This is the comparison snapshot from before the subsequent local event-filter
correction. The scheduler's later local changes are documented in
[scheduler-event-scope-20261112.md](scheduler-event-scope-20261112.md).

The comparison found **three undeployed runtime work groups**: the playback
position-timer fix, timed PAD, and the MUSIC-specific title/artist separation
and history-retention changes. Supporting tests, documentation, build wiring,
authorship and ignore-file changes also differ.

The live system was inspected read-only. No files, database rows, configuration,
packages or services were changed; nothing was installed or restarted.

## Exact deployed identity

All seven installed Rivendell packages report `4.5.0-cybercomp-5`. Each installed
package's file-checksum manifest has the same SHA-256 as the corresponding
retained revision-5 package's manifest. `dpkg -V` printed no discrepancies for
any of the seven packages. The live playback library, `rdairplay`, `caed` and
`rdvairplayd` also match the retained package payloads byte for byte by SHA-256.
The running RDAirPlay process maps that library path.

The live database reports schema **377**. This checkout declares **378**.
Checksums and paths are retained in [verification.json](deployment-comparison-20261112/verification.json).

## Source baseline and comparison scope

The comparison uses the retained source tree in the same build directory as
the matching revision-5 packages, not Git HEAD or a version-name assumption.
It was corroborated against the immutable revision-3 source archive: 3,023
files match; the only six differences are `lib/rdlogplay.cpp`, its load-gate
regression, and four Debian changelog/control files. These match the documented
Make Next correction and revision-4/5 packaging history. No archived files are
missing. This is retained build-source provenance; it is not a new reproducible
rebuild or an independently signed source attestation.

Compared source files with CRLF/LF normalized; other content differences were
retained. The snapshot covers Git-tracked paths plus untracked, nonignored
files, before adding this report:

| State against deployed build sources | Files |
|---|---:|
| Same content | 2,518 |
| Changed existing files | 32 |
| New files | 145 |
| Deleted in Git but already absent from deployed build | 2 |

Of the 145 new paths, 115 are under docs, 22 under tests, six under lib, plus
one SQL backup and one Python-cache file. Their absence from the source baseline
does not make them on-air feature changes. Full paths and Git-tracking status
are in [inventory.json](deployment-comparison-20261112/inventory.json).

## Undeployed runtime changes

### 1. Playback position-timer fix from this investigation

`RDPlayDeck::StopTimers()` now stops `play_position_timer`. The live revision-5
library omits that cleanup. This is the fix for the six automatic starts from
stale offsets, including Jane Child. The friend declaration, new tests,
load-gate regression additions, changelog and investigation evidence are local.

The associated source file also contains the separate, undeployed timed-PAD
helpers. Deploying the entire current file/build would include that other work.
The timer fix itself needs no database migration.

### 2. Timed PAD and database schema 378

Local-only functionality includes:

- Per-cut timed artist/title lists, validation, persistent enable state and a
  library editor with text-file loading.
- Intra-cut now/next updates, including seek, pause/resume, time scaling and
  timestamps crossing midnight.
- Timed metadata generation when rendering a log, storage on a destination cut
  or a companion `.txt` beside an exported audio file.
- Preservation of timed metadata when copying cuts and clearing it when audio
  is reset.
- The `CUTS.TIMED_PAD` and `CUTS.TIMED_PAD_ENABLED` columns, schema 377-to-378
  migration/reversion, database-check support and build/help documentation.

Two accompanying corrections are also absent from deployed revision 5:
`SendNowNext()` frees temporary default log lines before returning for an
unchanged update, and the renderer returns failure with an error when the output
audio file cannot be opened. These are in the timed-PAD development diff.

### 3. MUSIC-specific separation/history changes

The deployed scheduler counts title and artist separation using positions in
mixed scheduling history. The checkout adds `separationHistory()` so events
whose scheduler group is literally `MUSIC` count MUSIC-group carts instead.
Stabs, sweepers and other groups do not advance that song window. Other groups
retain the prior mixed-history behavior.

Maintenance additionally retains the required MUSIC song window across cleanup
and restarts. The associated tests and scheduler documentation differ too.
There is no additional database schema change for this work.

This implementation is **hard-coded to the group name MUSIC**. It is not a
general selection-filter or multiple-song-group solution, and this comparison
does not establish design approval for deploying it.

## Changes already deployed in revision 5

These parts of the checkout match the retained deployed source:

- Asynchronous CAE audio-load acknowledgement and failure/timeout handling.
- Skipping unrecorded/unavailable entries while respecting boundaries.
- Make Next automatic-advancement correction.
- Existing PLAY/SEGUE and voice-track transition fixes.
- Persistent randomized scheduler rotations and original generation optimization.
- The original scheduler history-maintenance improvements, before the later
  MUSIC-specific extension.
- ALSA/audio-device changes, JACK/HPI changes and audio-conversion work.
- Revision-5 package version and dependency changes.

The two Git-deleted `utils/rdalsaconfig/rdalsamodel.*` paths are already absent
from the deployed build; the moved `rdalsa/rdalsamodel.*` files match that build.
Several untracked scheduler/test files are also already part of its source.
Git's staged/unstaged/untracked labels therefore do not indicate deployment.

## Supporting local-only differences

Tests and test runners, investigation reports and screenshots, timed-PAD help,
build registrations, AUTHORS/ChangeLog credit, and ignoring AGENTS.md also differ.
`tests/check_debian_package_set.py` is new at that checkout path, while a package
verification copy was already delivered with revision 5; it is not a new
on-air feature. The SQL backup and Python cache are local artifacts.

## Existing files whose contents differ

- `.gitignore`
- `AUTHORS`
- `ChangeLog`
- `docs/airplay-make-next-stall-20261001.md`
- `docs/opsguide/pad.xml`
- `docs/scheduler-randomized-rotation.md`
- `docs/tables/cuts.txt`
- `lib/Makefile.am`
- `lib/dbversion.h`
- `lib/librd.pro`
- `lib/rdcut.cpp`
- `lib/rdevent_line.cpp`
- `lib/rdlogplay.cpp`
- `lib/rdlogplay.h`
- `lib/rdplay_deck.cpp`
- `lib/rdplay_deck.h`
- `lib/rdrenderer.cpp`
- `lib/rdrenderer.h`
- `lib/rdschedgeneration.cpp`
- `lib/rdschedgeneration.h`
- `lib/rdschedhistoryretention.cpp`
- `lib/rdschedhistoryretention.h`
- `rdlibrary/audio_cart.cpp`
- `rdlibrary/audio_cart.h`
- `rdlogedit/render_dialog.cpp`
- `rdlogedit/render_dialog.h`
- `tests/Makefile.am`
- `tests/rdlogplay_load_gate_test.cpp`
- `tests/scheduler_generation_test.cpp`
- `utils/rddbmgr/check.cpp`
- `utils/rddbmgr/revertschema.cpp`
- `utils/rddbmgr/updateschema.cpp`

## New runtime source files

- `lib/rdtimedpad.cpp`
- `lib/rdtimedpad.h`
- `lib/rdtimedpaddialog.cpp`
- `lib/rdtimedpaddialog.h`
- `lib/rdtimedpadstore.cpp`
- `lib/rdtimedpadstore.h`

The [existing-file diff](deployment-comparison-20261112/checkout-vs-retained-build.diff)
contains changes to the 32 existing files. New-file contents are not included
in that diff; their paths are listed in the inventory.

No deployment is authorized by this comparison. The previously planned
maintenance-window timer repair can be isolated from the timed-PAD schema
upgrade and the MUSIC-specific scheduler work.
