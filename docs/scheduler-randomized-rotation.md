# Persistent randomized music rotation

The scheduler draws from the unused, currently allowed carts in a rotation.
When there is pressure on artist spacing, it first narrows the draw to the
eligible artists with the most songs left. For an artist with N songs left,
the minimum distance from the first to the last draw is
(N - 1) times (artist separation + 1). Priority starts when this distance
takes up at least half the remaining span. With artist separation off, this
step is skipped. Ties among equally preferred carts are randomized.
After the rotation is exhausted, it starts a fresh random order.
Qt's bounded random generator avoids modulo bias. Production seeds come from
Qt's system-seeded global generator; fixed seeds exist only in test code.
Randomizing a database query cannot provide this memory. The older exclusion
of the last pool-size-minus-one selections can lock a stable pool into the same
order every rotation.

## Eligibility and repeat limits

A pool consists of a group, its normalized, sorted required scheduler codes,
and the permanent code exclusions that apply to that pool. `MAX_ROW=0` bans
remove matching carts from normal rotation membership. Bans for codes absent
from the pool do not split it when clocks change. Clock names and transient
artist/title/code restrictions do not create new rotations. Those restrictions
filter which waiting song can be used right now.

Title separation counts selections from the event's filtered pool. Artist
separation counts selections from the event's whole scheduler group across
all pools for the service. A cart picked by a different code filter in the
same group can block a subsequent pick of that artist. Selections from other
groups fall outside the artist window. Each event sets its own window length.

Those windows remain in effect when an exhausted bag refills. A cart selected
late in one rotation cannot return early in the next until its configured
separation permits it. The unit is selections, so the
elapsed time varies. The generator still reports any rule it has to relax
when no candidates remain. A refill itself never relaxes separation.
Maintenance retains the required history for each filtered title pool and
each artist group, including duplicate selections, so restarts and overnight
cleanup preserve the same counts.
Deploy the updated library and maintenance executable together.

History uses current cart group membership and the current code filters for
title pools. Required-code comparison ignores case and surrounding spaces.
Title separation compares **both**
artist and title, ignoring case and spaces. Two recordings of “With You” by
different artists can both qualify. Separate carts with the same artist and
title share a wait. This also means covers with different artist credits no
longer share a title wait. Artist separation still checks the artist alone.
Zero and disabled separation settings retain their prior meanings.

Intentional Copy Hours/manual log entries are unchanged and do not consume
scheduler selections or count toward these windows.
Selections are removed from every known overlapping pool for the same service.
Adding carts adds them to the unfinished bag; removing carts removes them.
Previously used carts do not re-enter just because generation restarts.

On first adoption of a pool, the scheduler starts with carts absent from
retained service history when possible. Once every waiting member has been
used, the whole pool becomes available again in a fresh random order. The
previous service selection is excluded when another equally preferred cart
exists. Existing title/artist separation provides longer
spacing across rotation boundaries.

If every unused cart is temporarily blocked, the scheduler keeps all those
carts waiting. It prefers a replacement that will avoid restarting their
artist, title or clock-code waits. Within that set it reuses the least
recently scheduled allowed cart. If every replacement conflicts, it uses
the oldest allowed cart. A waiting cart becomes a candidate again as soon
as its restrictions clear. When a reported rule relaxation admits only
normally banned carts, those selections use a separate fallback pool.

### Reading the generation report

A **Rotation reuse** entry identifies the log time, event, clock,
replacement and number of waiting carts. The indented lines identify the
waiting carts and the specific restrictions on each one.

* For title or artist separation, compare the earlier cart and selection
  number with the waiting cart. The report gives the configured separation,
  how many intervening selections have occurred and how many more are
  needed. It counts the filtered pool for titles and the cart group for
  artists. Review the event and the carts’ artist and title fields.
* For a code limit, review the named clock’s maximum and minimum wait.
  The report gives the service selections needed before the blocking
  match expires, assuming no further matches. It lists all triggering
  selections for limits up to three and the expiring match for larger
  limits. A forbidden transition names the preceding cart and both codes.
* Selection numbers refer to scheduler history for this service. They
  need not correspond to positions in the current log. A **Rule broken**
  entry means applying that rule would have eliminated every candidate.

An early reuse and a same-day repeat are different. A song can return in
the next round on the same date once its separation has elapsed.

In the clock's **Edit Rules for Code** dialog, **Or after a voice track**
also blocks that code after a voice-track marker or recording in the log.
Text markers do not interrupt that transition. Intervening audio does.
If the rule eliminates all candidates, the generator fills the slot and
reports the rule break with the voice track's log line. Voice tracks added
after generation do not cause an automatic reschedule.

The totals count actual rule relaxations, rotation reuse notices, and unfilled
slots independently. The detail lines below a reuse are not rule breaks.

### Airdate order

Log generation uses saved scheduler selections in airdate and log-line
order. A replacement uses only earlier airdates and skips the saved log
being replaced. New generated logs record their airdate. For older logs,
the scheduler can recover the date from the service's daily name template
or a matching name and airdate-based expiry date. Logs with an ambiguous
legacy date are excluded from this history.

The scheduler resumes a completed shuffle checkpoint when it belongs to
the last prior log in that timeline. Otherwise it reconstructs the waiting
pool from the retained earlier logs. Existing later logs are left as saved.

## Database extension and installation

Run this branch's `rddbmgr --modify` before using its log generator. It creates
`RDX_9F3A2D71_SCHED_ROTATION` even if the upstream schema is already 377. Fresh
database creation reaches the same path. The migration adds a nullable
`LOGS.SCHEDULER_AIRDATE` column without backfilling saved logs, and adds
`RULE_LINES.NOT_AFTER_VOICE_TRACK` with the condition off by default.
Re-running the migration validates and preserves existing state. The neutral
extension prefix and fixed namespace
suffix minimize accidental naming collisions; absolute future uniqueness
cannot be guaranteed.

`CYBERCOMP_VERSION.DB` tracks one CyberComp schema number: scheduler rotation
is migration 1, timed PAD is migration 2 and automatic segue fade is
migration 3. The per-service `FORMAT_VERSION`
below identifies the stored JSON format; it is not a schema version.

The single table has `SERVICE_NAME` as its primary key, `FORMAT_VERSION` (1),
and `STATE_JSON`. JSON contains each pool's membership and remaining carts plus
the last checkpointed scheduler sequence. The table uses the existing
`STACK_LINES` storage engine (MyISAM in the supplied backup), and the same
service-name collation as `SERVICES.NAME`. It does not change any existing
engine or the upstream `VERSION.DB` value. Database backups
must include the extension along with the scheduler history.

The downstream database checker recognizes this table, including after a core
downgrade. An unmodified upstream orphan-table checker does not know this
extension and may offer to delete it; do not approve that deletion if preserving
rotations. Normal upstream log generation does not update this state. Avoid
mixing old and new generators; missing recovery history is reported rather
than guessed. Deploy this branch's `rdmaint` as well: upstream maintenance
renumbers retained scheduler sequences, which is incompatible with persistent
checkpoints. Explicit service removal also removes its rotation state after
its history has been deleted successfully.

## Failure handling

Generation and maintenance use the existing per-service database advisory lock.
Both command-line and graphical generation build a private draft while the
saved log and its voice tracks remain available. The generator locks both log
tables briefly to publish the finished draft under the saved name. It then
removes the superseded voice tracks and notifies clients.
The scheduler saves prepared bag membership before inserting log/history rows,
then consumes the selected cart and saves a checkpoint after successful writes.
Preparing a choice never consumes it. A failed preparation stops before log
writes; a failed checkpoint stops further generation and preserves the recorded
selection. Restart replays contiguous history after the checkpoint to consume
that selection. Unreadable state, unsupported formats, missing history, and a
checkpoint ahead of history stop generation rather than reset rotations.

There is no cross-table transaction or power-loss atomicity claim for MyISAM.
Existing checked compensation handles ordinary partial-write failures. A hard
crash can still leave partial upstream rows or damage a MyISAM table, requiring
normal database repair or a consistent restore. The new state table does not
silently turn those failures into a fresh shuffle.

## Local validation

Three actual 2,000-cart rotations each use every cart once, with fresh ordering
after exhaustion and restarts/maintenance partway through later rounds.
Additional regressions cover temporary blocking, overlapping pools, library
membership changes, permanent bans, irrelevant clock bans, all-banned rule
relaxation, persisted-state validation, and failed writes/recovery.

The music-separation regression reproduces the Baby, Baby boundary case with
264 intervening songs and 162 imaging selections. Further cases cover
cross-pool artist conflicts and their retention after maintenance and restart,
filtered title windows, multiple rotations with imaging between songs,
and preservation of intentional copied log rows.

### FGR clock replay

The comparison covers December 26, 2026 through January 24, 2027. Each
run started with the same December 25 library, grid, cut restrictions and
FGR history at selection 57413. The original generator used 7266c04b with
the same benchmark airdate correction. Each run used a separate local
MariaDB instance with networking disabled.

To repeat on a disposable snapshot, run `scheduler_generation_benchmark`
with service FGR, an ISO airdate and seed 20261226 plus the zero-based day
index. After each day save the report and rotation state and rename the
benchmark log lines to that date. Keep the stack and rotation intact across
processes. The benchmark calls the clock generator for every assigned hour.
It excludes manual additions, copied hours, nightly maintenance and playout.
Maintenance and restart behavior are covered by the regression suite.

The audit matched every scheduler selection to its clock slot, checked
artist and title distances in each filtered pool and reconciled the
remaining carts with the stored rotation after each day. Each run filled
10,160 music slots including 80 separate 80sHot selections. All 430 FGRA,
338 FGRB and 195 FGRC carts appeared. No run relaxed a scheduling rule.

| Generator | FGRA reuses | FGRB reuses | FGRC reuses | Same-day repeats |
| --- | ---: | ---: | ---: | ---: |
| Original | 168 | 146 | 4 | 71 |
| Patched | 2 | 0 | 0 | 89 |
| Patched with longer separation | 3 | 0 | 0 | 0 |

The first two runs used title/artist separation of 110/10, 120/10 and
150/10 for A, B and C respectively. The longer test used 216/20, 180/15
and 165/15. Same-day repeats count additional appearances of a music cart
within each log. These figures describe one seeded run per configuration.
Changing the clock, library, starting history or seed can change the result.

On December 30 at 08:32:30, FGRA had two unused carts left, "Fighter"
and "Touch My Body". The clock allowed two consecutive 00S selections.
"Potential Breakup Song" and "Let's Get It Started" had already filled
those two positions. At the live settings the report identified both
blocking selections. The scheduler chose "Get Ready" to meet the wait.

In a separate growth check, ten new test carts per event joined the saved
rotations. The generator selected all 30 new carts on the first day without
clearing history. Three new A carts recurred after the next round started.

### Earlier benchmarks

Five matched station-clock benchmarks measured medians of 11.233 seconds and
14,220 queries for the original, versus 2.121 seconds and 3,903 queries for this
implementation. A 30-night station-clock simulation generated 5,184 music
selections and used all 958 permitted music carts, each 3-8 times. Its median
repeat interval was 906 music selections; the shortest was 116. Across all
groups, scheduling restrictions forced 425 early reuses, plus four existing
rule-relaxation warnings. These are disposable local database tests, not a
measurement of the complete production cron job or on-air playback.
