# Main station package update

Use `scripts/rivendell_cutover.py` from the bug fixes branch for the
`rivendell` desktop. The December 22 shell scripts in the temporary
package directory contained one day's log positions and process IDs.
Retire those scripts after that update.

## Before the break

1. Stage the script, the seven trusted Debian packages and `SHA256SUMS`
   in a private directory owned by `rd`. Verify the release and have a
   current database backup and the previous packages available.
2. From the station desktop as `rd`, run `python3 rivendell_cutover.py
   --check`. This reads engine, routing and main log state. Leave the
   station's audio routing service running.
3. Choose a long audio cart followed immediately by another audio cart
   with no intervening macro, hard start, segue in progress or log change.
   Keep the Aux logs idle. Check the next event against the saved log.
   Avoid edits during the update. Arrange an independent program feed
   outside this JACK server if the gap must be covered.
4. While the chosen cart is still playing, put the main log in **Manual**
   and immediately run the command below in the staging directory. Leave
   time for package verification and the dry run. Watch the console.
   If preflight fails, check the queue and return to Automatic promptly.

```sh
python3 rivendell_cutover.py --apply .
```

## What the script verifies

The script requires a newer release. It waits for a stopped main log on
the intended next ID plus a fresh finish from the same RDAirPlay process,
line, cart and cut. A reset deck serial can be zero. The saved line ID
determines the row to load after restart, even with a held-over event.

After a successful install, the replacement systemd invocation must own
both daemons. CAE and RIPC must report startup, own their listening
sockets and have both JACK playout channels available. The script allows
35 seconds for readiness and proceeds as soon as the checks pass.

RDAirPlay loads the log without autoplay. The script checks the new
client, queued row, ID and audio routes before Automatic and one Play
command. It checks for a matching audio start and running log, then
restores the previous idle Aux modes. Monitor the encoder return.

If the script halts, check the stage logs (`install.log`, `rdairplay.log`,
`stereo_tool.log`), `journalctl -u rivendell` and the displayed resume
row, ID and cart. A timeout can leave playout stopped. Check actual
playback before manually starting the queued item. Do not repeat an
unconfirmed Play command or rerun the installer as a recovery step.

## Timing

On December 22, the gap from the last finish to the next audio start
was 24.94 seconds. The installer began 8.56 seconds after the finish.
CAE reported ready 11.28 seconds after installation began, including
the five-second `[Tuning] ServiceStartupDelay` in `/etc/rd.conf`.
An early launch had already failed by then. The replacement client
and audio path took the remaining 5.09 seconds, including recovery.

Validate shorter delays on a matching test machine, including cold
boots and repeated warm restarts. The setting also allows audio devices
to stabilize at boot. The script leaves it unchanged.

Run `python3 -B tests/rivendell_cutover_test.py` from the source root
for offline regression tests.
