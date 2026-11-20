# Voice Track Cutoff Investigation

## Confirmed correction

`RDTrackerWidget::postData()` calculated the outgoing voice track's absolute
segue-start marker by subtracting the incoming cut's post offset from the
voice track duration.  That mixed a relative duration with an absolute marker
when the voice track had a nonzero start point.  The corrected calculation
subtracts the incoming post offset from the voice track's absolute end point.

`voicetrack_transition_test` covers fresh zero-start recordings, nonzero
incoming starts around the intro marker, an intro equal to the voice duration,
and a missing post marker.  Automake registers it with `make check`.

## Endpoint behavior retained

This correction changes only the outgoing voice track's segue-start marker.
It does not change the recorded cut's end point, segue-end marker, fade-down
marker, manual stops, or hard-time behavior.  The recording completion path
continues to save CAE's reported duration as the cut end and then copies the
reloaded end point to the log's segue-end and fade-down markers.  Track dragging
changes the segue-start marker and leaves those end markers intact.

## Unresolved live symptom

The user's required behavior is explicit: the incoming post is a timing marker.
Speech crossing it must remain audible through the voice's configured endpoint.
The usual reported workflow is recording while the incoming song plays, stopping
speech around the post, then Save/Next; sometimes the tracks are dragged. Hit Post
is rarely used and its arithmetic fix does not explain this usual workflow.
The user further confirmed that the cutoff happens most often in RDAirPlay during
unattended Auto playback. Manual-start segue settings are not the primary case.
The Hit Post command can deliberately move the incoming song so its post aligns
with the voice ending; that alignment is not evidence that voice samples were
discarded.

The source trace does not reproduce a case where a complete raw recording has
a shorter saved cut end.  Voice Tracker passes the system sample rate to CAE;
the LogEdit settings, CAE frame-to-millisecond conversion, and ALSA/JACK/HPI
recording setup use the same rate.  The preview and playout deck do stop at
the log's segue-end marker, so a shortened saved marker would cause the
reported cutoff.

The incoming song can start during recording through the second Start button
(`track2Data()`); this does not require Hit Post. The earlier investigation
incorrectly conflated those controls. This moves the widget into `DeckTrack3`
and records the voice position at which the song started. Incoming segue-start
notifications are ignored while recording. The Finished action calls
`FinishTrack()`, then follows `stopRecord`, `recordStopped`, `unloadRecord`, and
`recordUnloaded` before the cut and log markers are saved. Source inspection
alone does not prove that this complete recording/save sequence preserves the
reported speech tail. The recording-driven tests below cover this sequence,
but have not reproduced the station cutoff.

## Restored local backup evidence

The restored `production_fixture` database was queried read-only.  It has no
station WAV files, so it cannot compare raw duration with CAE's returned
duration or prove a recorded tail was shortened.

The fixture contains 1,809 `MUSIC` carts, 269 `GVT` carts, and two `VT`
carts.  The 409 retained GVT cuts have no talk-end marker.  Of those cuts, 288 have a
segue end; 106 occur before the cut end by at most 807 milliseconds.  Those
are GVT audio marker differences; without the audio, their intent and whether
they trim speech cannot be established.  All 665 log
rows that reference retained GVT carts leave their log end, segue start,
segue end, and fade-down markers unset, so playback uses the GVT cut markers.
The two retained VT carts have neither cuts nor log rows.

There are 76 source-Tracker log rows whose carts and cuts are absent from the
fixture.  None sets a log end point; 48 set a segue end and 40 set a fade-down
point.  Thirty-six rows set a segue end while leaving fade-down unset, and
four use different segue-end and fade-down points.  Since their corresponding
cuts and WAV files are absent, these persisted marker patterns identify
possible playback stops but do not establish the reported raw-audio mismatch.

The restored station's `RDAIRPLAY_CHANNELS` rows have no nonempty `START_RML`
or `STOP_RML` commands. This rules out those saved channel commands in this
backup, not every possible live macro or hard-time event.

To resolve that live case, capture one affected recording before any edit:

1. The raw WAV header sample rate, frame count, and duration.
2. CAE's `UnloadRecord` frame count and returned milliseconds.
3. The resulting CUTS `END_POINT`, `LENGTH`, `SEGUE_START_POINT`,
   `SEGUE_END_POINT`, and `FADEDOWN_POINT`.
4. The corresponding saved log-line start, end, segue-start, segue-end, and
   fade-down markers after reload.
5. CAE stop/fade commands at preview and on-air playback.

That comparison separates an incorrect recorded metadata endpoint from a
later playback stop without changing global transition or trimming behavior.

## Astra review and real audio evidence, 2026-09-26

A separate endpoint defect was reproduced before repair: when only a log start
was set, `RDLogLine::setEvent()` calculated its duration using the unset log end
(-1), producing a negative effective length. Both loading paths now resolve
inherited cut endpoints before calculating length. Regression coverage checks
start-only and end-only overrides. This is not claimed as the post cutoff cause.

`voicetrack_audio_test` exercises the actual `RDTrackerWidget::segueStartData`
and `StartNext` preview path, and the actual `RDLogPlay` automatic transition
path, through real CAE and dummy JACK. A synthetic voice occupies the left
channel and music the right. Music starts 500 ms into the voice and has a post
2,000 ms into the music. The voice endpoints are before, at, and after that post.
The driver saves and reloads the lines using `RDLogModel`, selects cuts through
`setEvent` as the tracker does, and asserts the endpoint/segue/fade markers survive.
Captured results from `artifacts/audio/post-review-05/results.json`:

| Controller | Configured voice endpoint | Captured voice duration | Voice beyond music post |
| --- | ---: | ---: | ---: |
| Tracker | 2,000 ms | 1,997 ms | Ends before post |
| Tracker | 2,500 ms | 2,508 ms | Approximately at post |
| Tracker | 4,000 ms | 3,994 ms | 1,483 ms |
| On air | 2,000 ms | 1,997 ms | Ends before post |
| On air | 2,500 ms | 2,508 ms | Approximately at post |
| On air | 4,000 ms | 4,000 ms | 1,443 ms |

All six cases passed a 150 ms scheduling tolerance. The captures demonstrate
continued voice output after the post and respect shorter explicit endpoints.
They use prepared, saved and reloaded log lines: they do not exercise live
microphone recording, waveform editing, the complete UI, or physical station
audio hardware.
The tracker driver bypasses waveform completion callbacks while retaining its
actual segue controller. The reported recording/edit workflow remains unresolved.

To repeat on an isolated Linux test machine with local test rd.conf:

```sh
python3 tests/run_voicetrack_audio_test.py \
  --build /path/to/configured/build \
  --socket /path/to/test/mysql.sock \
  --seed rivendell_test_playback \
  --output /path/to/new/capture-directory
```

The runner refuses an existing CAE/JACK process or nonlocal/non-test configured
database, creates a unique disposable database copy, and restores rd.conf and
stops its own audio processes on exit. Keep these local fixture databases and
their production-derived seed data private.

## Unattended Auto follow-up

Added `airplay-overlap` to the permanent audio regression. It loads a saved
three-entry log through `RDLogPlay::load()`, starts only the first entry manually,
then lets Auto start the voice and incoming song. Three decks overlap on
alternating output ports. The test asserts three active decks before and after
a log refresh at 1.5 seconds. The preceding cut ends around the incoming song's
post while the voice continues; channel-separated capture measures that tail.

| Playback library | Captured 4-second voice | Voice beyond incoming post |
| --- | ---: | ---: |
| Current branch | 4,000 ms | 1,466 ms |
| Baseline 4.5.0 | 3,994 ms | 1,483 ms |

Both passed. Artifacts are `artifacts/audio/auto-overlap-01` and
`artifacts/audio/auto-overlap-baseline-01`. The baseline comparison links the
same driver against the unchanged baseline library; test-only copied headers
add friend access without changing library behavior. Both runs use the same
CAE server, whose source has no changes in this branch. This does not reproduce
the station cutoff or demonstrate that it has been fixed.

To run only this additional case, add `--mode airplay-overlap` to the runner.
Remaining evidence needed is an affected voice WAV and its contemporaneous
saved log/cut records, ideally with RDAirPlay/CAE logs around the cutoff. The
backup's source-Tracker entries lack their corresponding retained cuts, so they
cannot supply this comparison. Check any actual hard-time or macro event at the
cutoff without treating the song's post marker as an instruction to stop voice.

## Full recording, Save/Next, and drag coverage

The user clarified that the marker is the incoming song's intro/post, and that
the installed station version is **v4.4.1**. It is not the voice's own end or
segue-end marker. Live `FinishTrack()` does not call `postData()`; only Hit Post
and Import Track perform that alignment.

The permanent audio driver now records a synthetic microphone tone through
actual CAE/JACK input. It loads the tracker widget with real waveform surfaces,
starts the preceding song, presses Record, starts the incoming song while still
recording, finishes, waits for recording unload/save, and selects Next. It
reloads the saved cut and log, then either previews through the tracker or loads
the entire log in Auto and manually starts only the first song. An optional
incoming-track drag uses the widget's actual drag and save functions.

The test does not supply the resulting voice endpoints. It compares raw WAV
frame count with the saved cut end, log end, segue end, and fade-down point,
then measures the emitted PCM. Dummy JACK's sample clock can differ from the
wall-clock recording timer, so playout is checked against the actual recorded
samples rather than the requested recording interval.

Current 4.5.0 feature-branch results:

| Workflow | Raw recording | Captured voice | Voice beyond incoming post |
| --- | ---: | ---: | ---: |
| Record, Save/Next, tracker preview | 4,017 ms | 4,017 ms | 1,483 ms |
| 30-second recording, Save/Next, Auto | 30,813 ms | 30,813 ms | 2,232 ms |
| Record, drag incoming song 20 pixels, save, Auto | 4,017 ms | 4,017 ms | 856 ms |
| Record ending just beyond a 3,400 ms incoming post, Auto | 4,110 ms | 4,040 ms | 106 ms |

Each passed the 150 ms duration/transition tolerance; the near-post case has a
70 ms capture difference and is not sample-exact. This covers the
recording and drag operations missing from the earlier prepared-marker tests.
It does not yet establish the cause of the user's station cutoff.

Successful artifacts under the isolated validation directory are
`artifacts/audio/live-record-tracker-20260926_224531`,
`artifacts/audio/live-record-auto-long-20260926_224554`,
`artifacts/audio/live-record-auto-drag-20260926_224950`, and
`artifacts/audio/live-record-auto-nearpost-20260926_225126`.

Run these modes with `--mode record-tracker` or `--mode record-airplay`, and an
explicit `--voice-end` in milliseconds. `--music-post` changes the incoming
intro marker; `--drag-incoming-pixels 20` exercises a saved drag. The runner
retains a fixture manifest, atomic saved-marker JSON, WAVs, and timestamped CAE
mixer commands. Recording modes bind a temporary localhost HTTP responder on
port 80, refusing an existing service. Peak/hash requests return unavailable;
this does not simulate rdxport or verify waveform peak contents. Notifications
stay on a private loopback listener. Test services and rd.conf are restored at
exit.

Early full-workflow attempts were invalidated by test setup issues, including
uninitialized notification/waveform state and a copied JACK startup command.
Timestamped CAE output showed `clientStartData()` blocking for its one-second
sleep, receiving queued voice and song play commands together, and subsequently
stopping voice on the already-running frontend timer. That was a CAE startup
interference, not evidence of an incoming-post stop. The runner now removes
copied JACK client commands only from its unique disposable database, honors
HTTP 100-continue, and waits for capture PCM before starting playback.

## Installed-version comparison

The station's v4.4.1 predates two upstream changes already included in our 4.5.0
base: `7d7c9eef` removed an RDPlayDeck end timer associated with clipping, and
`948ae24c` made playback timers precise and adjusted ALSA/JACK end timing to
address truncated playout. Their presence is not proof that this specific
incoming-post symptom is fixed.

Built the original `v4.4.1` library, rdalsa, and CAE in the isolated
`station-4.4.1` directory. The same recording driver links against that library;
test-only friend declarations expose the existing controller methods without
changing their behavior. The test seed and both disposable database clones
retain schema 376. These runs use the old CAE as well as the old playback
library.

| v4.4.1 unattended Auto workflow | Raw recording | Captured voice | Voice beyond incoming post |
| --- | ---: | ---: | ---: |
| Record, start incoming song, Save/Next | 4,110 ms | 4,110 ms | 1,576 ms |
| 30-second recording, start incoming song, Save/Next | 30,766 ms | 30,766 ms | 2,256 ms |

Both cases passed. Evidence is in
`artifacts/audio/station441-record-auto-4000-20260926_225738` and
`artifacts/audio/station441-record-auto-30000-20260926_225759`.
The shared-library protocol/load-gate tests and voice transition regressions
also passed on the current branch after the recording harness changes.

The reported cutoff remains unresolved on both versions in this local JACK
setup. These results do not establish behavior on the station's physical audio
backend and do not justify attributing its cutoff to the upstream timer fixes.
The next necessary input is one affected voice WAV and a fresh database backup
while that cart, cut, and log still exist, identified by log name and cart
number. The supplied backup lacks the retained source-Tracker cuts needed to
compare the affected recording with its actual playback markers.
