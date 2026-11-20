# Music song separation fix — October 24, 2026

Music title and artist separation now count scheduled songs in the station's
existing `MUSIC` group, across all music categories. Stabs, sweepers, and other
groups no longer advance those windows. Existing numeric settings remain:
FGRA's 411-title setting protects the previous 411 music selections.

Eligibility is checked before the rotation draws a cart, including after a
bag refill. Thus the Baby, Baby repeat with only 264 intervening songs remains
blocked even though 162 nonmusic selections advanced the global scheduler
sequence. This uses the existing separation settings, without adding an
elapsed-hours cooldown or changing the persisted rotation format.

Maintenance retains the complete song window, including repeated selections,
alongside its existing global rule window and latest-per-cart history. That
keeps song counts consistent across cleanup and generation restarts.

Other groups, code sequencing rules, and existing reported rule relaxation
retain their previous behavior. Intentional copied hours are untouched and
remain outside scheduler selection/history accounting.

## Verification

- Compiled the finalized incident regression against the original library:
  **failed**, specifically because Baby, Baby was selected despite only 264
  intervening songs. The fixture includes an older safe alternative outside
  the 411-song window, so failure does not depend on unavoidable relaxation.
- Full `scheduler_generation_test` with the fixed library: **passed** on a
  disposable local MariaDB fixture restored from the September 26 backup.
- Separate title and artist regressions cover an exhausted bag, 264 songs,
  162 imaging selections, another 2,000 imaging selections, maintenance,
  and restart.
- Four batches totaling 72 music selections and 216 imaging selections verify
  title/artist spacing through multiple rotations and restarts. All 18 music
  members remain reachable. A saved copied row retains its manual source,
  cart, and destination time.
- Existing three 2,000-cart rotation coverage, service isolation, permanent
  exclusions, rule relaxation, locking, partial-write recovery, and maintenance
  checks passed. Expected SQL permission failures are deliberate fixtures in
  this suite, not test failures.
- Pure `scheduler_rotation_test`: **passed**.
- Scheduler library, `rdlogmanager`, and `rdmaint`: **built successfully**.

Local build/log directory:
`/root/.cache/rivendell-log-generation-validation/music-separation-20261023`.
The local `/etc/rd.conf` was restored after each database test. No live database,
station settings, copied hours, packages, or station services were modified.

This is a tested source fix. It has not been installed on the station. Deployment
must include the updated library and maintenance executable; already-generated
logs are not rewritten by this source change.


## November 12 local correction

The earlier MUSIC-specific implementation described above is superseded locally.
Separation and maintenance now use the selected event category and scheduler-code
filters, including permanent clock exclusions. See
[scheduler-event-scope-20261112.md](scheduler-event-scope-20261112.md) for the
implementation and isolated before/after tests. This has not been deployed.
