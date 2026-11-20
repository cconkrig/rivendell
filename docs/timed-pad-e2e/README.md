# Timed PAD end-to-end qualification — 2026-10-25

This evidence predates the separate CyberComp table migration. Audio and PAD
behavior were verified with the former CUTS-column storage; rerun the current
integration tests for the new storage layout before deployment.

**Result: PASS.** Passing run: `20261025-145339-bbb51e`.

The test used a generated 90-minute, 48 kHz, mono PCM16 show with seven
identifiable tone segments and corresponding artist/title entries. It ran the
RDAirPlay `RDLogPlay` playback engine against real `caed`, `ripcd`, `rdpadd`, and
`rdxport.cgi` processes. No private playback state, fake CAE responses, or
mock import/export responses were used in this run.

## Isolation

The lab had its own MariaDB server and data directory, audio store, JACK dummy
server, and mounted configuration. Separate network, process, IPC, and mount
namespaces contained the services. The network had only loopback and no external
route. The actual station was not accessed or changed. All lab services stopped
after the run; the passing manifest records this explicitly.

## Results

Each playback case passed on both the original imported cut (`810001:001`) and
the rendered/reimported cut (`810002:001`):

| Case | Observed result |
| --- | --- |
| Start at 00:00 | Opening artist/title emitted; 330 Hz output recorded |
| Pause/resume | Playback position held during a seven-second pause; recorded output was silent; no future song PAD was emitted; resume selected the current song and subsequently advanced to the next cue |
| Start at 45:04 | Midpoint artist/title emitted immediately with 4,000 ms remaining for that song; 660 Hz output recorded; next cue switched to 770 Hz |
| Start at 89:55 | Closing artist/title emitted with 3,000 ms remaining; 880 Hz output recorded; final cue switched to 990 Hz |
| Natural end at 90:00 | CAE finished playback and outgoing `now` PAD cleared |
| Render/reimport | Entire show rendered through the real export CGI and imported through the real import CGI; generated companion text loaded through the editor's actual **Load Text File…** chooser, validated, enabled, and saved |

All four audio versions contain exactly **259,200,000 samples**, with identical
decoded PCM SHA-256:

```text
2a848e29b3658d89cebcbb24fe39e9a8b660ccee879bb8aec01fb4b14345ef20
```

The generated text retained all seven entries exactly. An independent TCP PAD
receiver and the shipped `pypad_filewrite.py` consumer captured the song changes.
Both source cuts produced the expected artist/title and cut identity. Resume
durations were clipped to the remaining audible portion of the current song.

All **14 emitted song updates** matched the independently recorded output.
Estimated PAD arrival lag behind the recorded tone onset was **40–280 ms**,
measured at **20 ms resolution**. Audio correlation uses timestamps from each
JACK capture callback, including during the long file conversions; it does not
assume an uninterrupted relationship between accumulated frames and host time.
The capture reported zero dropped frames.

The passing service run completed 104 assertions and captured 28 TCP PAD
documents, including 14 song updates and the surrounding state changes.
The repeat also passed 55 standalone checks and 36 database/PAD regression
checks inside the private lab namespace. This included a new regression for
explicit timezone offsets on timed song timestamps. The real test exposed a
missing-offset issue; the branch now preserves the offset while retaining
millisecond precision.

## Evidence

The passing run directory contains:

* `manifest.json`: isolation, result, stopped-service confirmation, audio checks,
  pause checks, and full PCM hashes.
* `actions.jsonl`: actual transport requests and acknowledgments.
* `tcp-pad.jsonl`: independently captured TCP PAD documents.
* `pypad-output.txt`: output from the shipped PyPAD file writer.
* `audio-pad-sync.json`: each of the 14 measured audio/PAD boundaries.
* `metadata-verification.json`: identities, timestamps, and clipped durations.
* `audio-capture.json` and `audio-capture.json.blocks.jsonl`: recording integrity
  and per-block timing evidence.
* `reimport-timed-pad.png`: actual editor after loading the rendered text file.
* `http-requests.jsonl` and service logs: real CGI operations and playback.

Full generated audio, both imported cuts, rendered audio, and the recorded JACK
output are retained under
`/tmp/rivendell-timed-pad-e2e-20261025-145339-bbb51e` in the WSL test environment.
The report directory contains the small evidence files rather than copies of
the large audio assets.

## Scope

Playback ran in real time over beginning, midpoint, and end windows on the
90-minute files. The complete 90-minute audio was rendered, reimported, and
sample-verified. An uninterrupted 90-minute playback soak, physical audio
hardware, and external transmitter/streaming destinations remain untested.

The work remains uncommitted on `feature/timed-pad`; nothing was deployed.

## Reproduction

After configuring a disposable Linux build, run:

```sh
python3 tests/prepare_timed_pad_e2e.py /tmp/rivendell-timed-pad-build
python3 tests/run_timed_pad_e2e.py /tmp/rivendell-timed-pad-build docs/timed-pad-e2e
```

The runner needs local root for namespaces and its private MariaDB bootstrap,
JACK with the dummy backend, and the Python MySQLdb module for the shipped PyPAD
consumer. The qualification downloaded the Ubuntu Python module package into a
temporary directory and extracted it there, without installing a system package.
The standard build dependencies and the configured library/application build
are also required. Additional boundary inspection is available through
`tests/verify_timed_pad_audio_sync.py` and `tests/verify_timed_pad_metadata.py`.
