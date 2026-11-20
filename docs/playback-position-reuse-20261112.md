# Playback deck position reuse — 2026-11-12

Status: local fix; timer, log-engine and full-duration recorded audio
verification passed. Nothing was installed, updated, restarted, or changed
on the on-air Rivendell machine during this fix/test task.

## Incident and mechanism

The November 12 live investigation found six nonzero automatic start positions:
185313, 177447, 202155, 177348, 178541 and 202245 milliseconds. The final
incident was Jane Child, cart 11200: start at 18:13:24.289, position 202245 ms,
next element at 18:13:57.090, and song finish at 18:14:02.791 Eastern.
The library cut start/end/segue markers were normal. The incoming position
matched elapsed time since the previous occupant of the same audio stream,
within 80 ms in all six cases.

`RDLogPlay::FreePlayDeck()` disconnects outgoing deck signals, resets the deck,
and marks it reusable. `RDPlayDeck::reset()` calls `StopTimers()`, but that
helper omitted `play_position_timer`. Its timeout connection is an incoming
connection from a child QTimer and survives `deck->disconnect()`. The surviving
timer continues to compute elapsed time from the old start clock. Once the
deck is assigned the incoming line and its signals are reconnected, the next
timeout writes that old elapsed time into the incoming log line.

The asynchronous load gate waits for LP+ before calling `play()`. During this
wait, stale position ticks can reach the incoming line. If that value is below
the song length, the existing out-of-bounds check accepts it, and playback
begins near the end of the file.

## Origin

The upstream source at this checkout's base, commit `3c83d2d45`, already omits
the position timer from `StopTimers()`. Its `FreePlayDeck()` has the same
`disconnect()` then `reset()` order. Neither omission was added by this branch.
The local diff does introduce the asynchronous load gate (`StartLoadedAudioEvent`
and pending load callbacks), moving the actual `play()` call across an event-loop
wait. The inherited cleanup bug and that new wait together explain this
version's regression. This is evidence about our upstream base, not a claim
about the latest upstream release.

## Fix

Stop `play_position_timer` in the shared `StopTimers()` helper. This covers reset,
clear, replacing a cart and cancelling a pending load. Do not zero log-line cue
positions: intentional cue and pause/resume positions retain their existing
semantics. No scheduling, clocks, transitions, audio markers, routing, or database
schema changes are part of this fix.

## Local validation

Built a disposable copy of the current working source at
`/tmp/rivendell-position-20261112` in local Ubuntu WSL. Existing unrelated
working-tree changes were preserved; this was not a live installation.

- Unpatched timer regression: 26 checks, 14 expected failures; all six incident
  offsets contaminated the incoming position. Active/fading and pause controls
  passed.
- Unpatched real `RDLogPlay` delayed-LP+ regression: failed because the old deck
  clock changed the waiting song's position.
- Patched timer regression: all 26 checks pass.
- Patched log-engine regression: all six offsets leave the incoming position at
  zero and request `PP` at the cut start marker plus `PY` for the full song.
- Existing load-gate/Make Next/boundary checks, CAE protocol checks, voice-track
  transition checks, and 55 timed PAD assertions pass against the fixed library.

The runner creates fresh MariaDB data and a synthetic database in a private
mount, network, IPC and process namespace. Its network contains only loopback
and no external route. Configuration bind mounts exist only in the child
namespace. No station database or audio library is used. Expected messages about
an absent PAD server are unrelated to the playback assertions.

Run after building the listed test binaries and `utils/rddbmgr/rddbmgr`:

```sh
sudo python3 tests/run_play_deck_position.py /tmp/rivendell-position-20261112
sudo python3 tests/run_play_deck_position.py /tmp/rivendell-position-20261112 --audio
```

The audio variant additionally requires the built `cae/caed`, dummy JACK,
`jack_rec`, and `play_deck_reuse_audio_test`. It generates a full-length 241.110
second song with identifiable opening and ending tones, reuses a deck seeded
with the incident's 202245 ms old clock, and records actual CAE/JACK output.
It checks natural completion, recorded duration, and both endpoint tones.
An initial extra audio trial used a 44.1 kHz fixture against 48 kHz JACK and
failed the duration check: its raw captured duration was 221.51975 seconds,
exactly the 44.1/48 sample-rate ratio of the source duration. That fixture was
corrected to 48 kHz throughout. The final check judges duration by recorded
samples rather than assuming dummy JACK follows the host wall clock.

## Recorded audio result

The corrected 48 kHz fixture passed through the real local CAE and dummy JACK
engine, with the incident's old 202245 ms clock seeded before deck reuse:

- CAE sought to the proper 548 ms library start marker, with zero added seek.
- CAE requested the full 241110 ms at speed 100000.
- The log line reached its natural Finished state.
- Captured audible duration: **241.1099375 seconds**, versus 241.110 expected.
- Opening tone: **440 Hz**; closing tone: **1320 Hz**.
- All five regression executables passed in the same isolated run.
- `rdairplay` and `rdvairplayd` both built against the fixed library.

Dummy JACK processed the audio faster than host wall time (220713 ms measured
by the driver). Sample duration and endpoint tones are the authoritative audio
checks here; this is not a qualification of real-time hardware clock pacing.

Evidence logs, analysis and source/library hashes are in
[`playback-position-reuse-20261112/`](playback-position-reuse-20261112/).
The final recording remains in the disposable WSL fixture under
`/tmp/rivendell-position-20261112/position-fixture-4f023ebf/full-song.wav`.

## Release boundary

No release package has been produced or installed. The working tree already
contained unrelated unreleased changes before this task; do not deploy the
whole disposable build as a station update. A maintenance package should carry
only this fix on the intended station baseline and be tested as that artifact.
Deployment and an on-air acceptance check must wait for the user's maintenance
window. The local dummy
JACK check does not qualify physical hardware or the live processing/stream path.
