# Automatic playback stalled after Make Next

The supplied operations log records the last song finishing at
2026-10-01 17:00:18.324 EDT, with no subsequent CAE load attempt. The screenshot
shows Auto, no next STOP, and the 17:00 Make Next jingle still cued. The same
log has long playback gaps after songs finish at 20:02:39 on September 30
and 01:01:12 on October 1. The supplied debug file is empty.

## Cause and correction

The downstream unrecorded-track/unavailable-entry skip change added a hard-time
boundary check before evaluating whether an entry was playable. That check
also rejected the playable hard-timed entry already cued by Make Next. When
the outgoing song finished or reached its segue, normal automatic advancement
therefore failed to load the cued entry. The next timed callback could cue
another entry without starting it, prolonging the silence.

Restore upstream advancement for playable hard-timed entries. Keep the existing
skip boundary checks restricted to metadata or unavailable entries. Preserve the
following boundary's actual PLAY/SEGUE transition in the lookahead. No new
timing policy, recovery timer, production setting, or schema change is added.

The prior regression suite tested direct timed starts and skip boundaries but
did not test the complete Make Next callback followed by outgoing-song completion.

## Verification and delivery

`rdlogplay_load_gate_test` now executes the actual Make Next callback while a
song is playing, verifies that it sends no stop/fade and starts no destination,
then completes the song and checks that the cued entry loads, starts, and
continues past an unrecorded voicetrack. It also covers PLAY, SEGUE, advancement
at the outgoing segue, and completion during an active grace wait.

The added Make Next regression failed against the unchanged downstream library
with "Make Next stalled when the outgoing song finished" and passed after the
correction. The full-feature build also passed `voicetrack_transition_test`,
`rdcae_protocol_test`, `rdlogplay_load_gate_test`, and `scheduler_rotation_test`.
The audio feature check confirms all previously required backends/codecs.

An isolated real CAE/JACK Make Next capture cued the incoming PLAY entry two
seconds into a four-second outgoing cut. The outgoing audio lasted 3.99995
seconds; incoming audio began 4.06349 seconds after outgoing audio began.
The previous three-deck Auto/refresh/voicetrack capture also passed. These are
synthetic local audio tests, not measurements from the station.

Revision 4's playback correction passed the tests above, but its delivered
companion packages retained exact dependencies on revision 3. APT rejected
that bundle before installation. The original package verification failed to
check these relationships.

Revision `4.5.0-cybercomp-5` derives the four companion dependencies from
`${binary:Version}` and retains the tested playback binaries. The permanent
`tests/check_debian_package_set.py` rejects the revision 4 bundle and accepts
revision 5. An actual APT upgrade from all seven revision 3 packages to revision
5 passed in the isolated systemd test container. All seven packages were
configured, `dpkg --audit` was empty, and the Rivendell service was active.

The application version and existing package structure are retained. Linux compilation and
isolated tests do not establish station or physical-audio-hardware qualification.
Nothing is installed on the station by this work.

Local evidence is retained in WSL under
`/root/.cache/rivendell-log-generation-validation/artifacts/make-next-*20261001*`.
