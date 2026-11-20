# Event-scoped artist/title separation — November 12, 2026

Implemented and tested locally. No live system access or changes were made for
this task. The earlier playback timer fix and unrelated working-tree changes
were preserved. Nothing was installed, committed, pushed or released.

## Required behavior and implementation

Artist/title separation uses the category and scheduler-code filters selected
in the clock event. There is no category-name special case.

`GenerateMusicSchedEvent()` already constructs a candidate pool from the selected
scheduler group, up to two required codes (all selected codes must match), and
permanent clock code exclusions (`MAX_ROW=0`). Both separation checks now receive
that same pool's cart IDs. They count the most recent matching selections in the
service's history. Out-of-category selections, selections missing a required
code, and permanently excluded carts do not advance that window. Duplicate
artist/title metadata on different carts still blocks the duplicate correctly.

This uses current catalog membership, matching the pool used for candidate
selection. Case and surrounding spaces in scheduler codes retain the existing
matching behavior. Temporary rule restrictions leave the underlying pool intact.
Disabled/zero separation, other code sequencing rules, rotation state, reported
rule relaxation and intentional copied/manual log rows retain their meanings.
No settings or database schema were added.

History maintenance reconstructs the same filters from EVENTS, CLOCK_LINES,
RULE_LINES and the catalog. Each distinct filtered membership set retains its
own selection-count window; identical sets use the largest required window.
Broad and narrow events sharing a category therefore cannot discard one
another's needed history. Current latest-per-cart and mixed-history retention
for other rules is preserved. Missing query data aborts maintenance before
history deletion. History is still maintained separately for each service under
its existing advisory lock.

## Local validation

The runner starts a new MariaDB instance and synthetic schema in a private
network/mount/IPC/process namespace. Only loopback exists, with no external
network route. It uses no live database, audio library or station configuration.
Its bind-mounted rd.conf exists only inside the test namespace.

The saved pre-fix scheduler implementation failed the new regression by selecting
a cart whose duplicate title/artist should still have been blocked. The control
compiled the original scheduler, event-generation and retention source directly
into the test executable against unchanged supporting library functions.

The fixed implementation passed the complete scheduler generation suite:

- Six event-filter scenarios: title and artist separation, each with zero,
  one and two required codes, across arbitrary categories and MUSIC.
- Missing-code selections within the same category, matching codes in a
  different category, permanent exclusions, code whitespace/case, and clock
  name case differences.
- Duplicate titles/artists on different carts, deliberately blocked remaining
  rotation entries, and the existing fallback selection behavior.
- Separate broad/narrow history windows, duplicate-history preservation,
  cleanup after 1,000 irrelevant selections, and context reconstruction after
  restart for every new scenario.
- Existing 264-song/162-imaging rollover cases, 72-song/216-imaging repeated
  rotations, and copied-log preservation.
- Three 2,000-cart rotations, service isolation, permanent bans, reported rule
  relaxation, advisory locks, checkpoint recovery, permission/failure injection,
  and parent/child history cleanup checks already in the full suite.

The fixed suite exited 0; the original-implementation control exited 1 at the
expected new assertion. SQL permission errors in the fixed-suite log are
intentional denied-write tests whose recovery assertions passed.

The library, scheduler test, RDLogManager and rdmaint all built successfully.
The final edits after execution only wrapped long source lines without changing
expressions or string contents. A scoped whitespace check passed. The recorded
source hash also confirms the playback timer fix source was unchanged.

Run with a locally built disposable tree containing the updated library,
`tests/scheduler_generation_test` and `utils/rddbmgr/rddbmgr`:

```sh
sudo python3 tests/run_scheduler_scope_test.py /tmp/rivendell-position-20261112
```

[Evidence, source hashes and runtime diff](scheduler-event-scope-20261112/)
are retained locally. The November 12 deployment-comparison report remains a
snapshot of the checkout before this follow-up correction. This revised scheduler
behavior has not been deployed; live Rivendell remains unchanged.
