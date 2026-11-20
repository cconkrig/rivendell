# Persistent randomized music rotation

The scheduler draws uniformly from the unused, currently allowed carts in a
rotation. After the rotation is exhausted, it starts a fresh random order.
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

Title and artist separation count selections from the pool configured for
that clock event: its selected category (scheduler group), both required
scheduler-code filters when set, and the clock's permanent code exclusions.
All required codes must match. Category names have no special treatment.
Selections outside that pool do not advance its separation windows. Temporary
artist/title/code-rule restrictions still leave the underlying pool unchanged.

Those windows remain in effect when an exhausted bag refills. A cart selected
late in one rotation cannot return early in the next until its configured
separation permits it. This provides selection-count spacing, not an
elapsed-hours minimum. Existing reported separation relaxation remains available
when the rules leave no candidate; a refill itself never relaxes separation.
Maintenance retains the full required history for each distinct filtered pool,
including duplicate selections, so restarts and overnight cleanup preserve the
same counts. Overlapping broad and narrow filters retain independent windows.
Deploy the updated library and maintenance executable together. No additional
schema or rotation-state format change is required.

History membership uses the current category/code-filtered cart pool, matching
normal candidate selection. Required-code comparison ignores case and surrounding
spaces, as it does during generation. Artist and title comparison and the
existing disabled/zero separation settings retain their prior meanings.

Intentional Copy Hours/manual log entries are unchanged and do not consume
scheduler selections or count toward these windows.
Selections are removed from every known overlapping pool for the same service.
Adding carts adds them to the unfinished bag; removing carts removes them.
Previously used carts do not re-enter just because generation restarts.

On first adoption of a pool, carts absent from retained service history get
priority. Missing old history cannot prove that a song was never played. Once
every waiting member has been used, the whole pool becomes available again in
a fresh random order. The previous service selection is excluded when another
unused allowed cart exists. Existing title/artist separation provides longer
spacing across rotation boundaries.

If dynamic rules block every waiting cart, the scheduler reports `Rotation
reuse: all unused songs are blocked by scheduling rules`, uses the least
recently scheduled allowed cart, and keeps the blocked carts waiting. Existing
reported rule relaxation remains; if it admits only normally banned carts,
those selections use a separate fallback pool. Narrow and overlapping
categories can force reuse; no scheduler can guarantee no repeats while also obeying restrictions
that leave only already-used songs available. Guarantees are per cart, not
duplicate copies of the same recording stored in different carts.

This tracks scheduling, not actual on-air playback. Regenerating logs consumes
further selections. The station backup has 1,809 MUSIC carts, but its active
FGRA/ FGRB/ FGRC requirements admit only 964. The active clocks prohibit six of
those with a `Halloween` code, leaving 958 currently permitted music carts.
The other 845 need an operator's classification decision; this change does not
assign codes or change seasonal restrictions.

## Database extension and installation

Run this branch's `rddbmgr --modify` before using its log generator. It creates
`RDX_9F3A2D71_SCHED_ROTATION` even if the upstream schema is already 377. Fresh
database creation reaches the same path. Re-running the migration validates
and preserves existing state. The neutral extension prefix and fixed namespace
suffix minimize accidental naming collisions; absolute future uniqueness
cannot be guaranteed.

`CYBERCOMP_SCHEMA` tracks `scheduler_rotation` at migration version 1 alongside
other CyberComp components. The per-service `FORMAT_VERSION` below identifies
the stored JSON format; it is separate from the database migration version.

The single table has `SERVICE_NAME` as its primary key, `FORMAT_VERSION` (1),
and `STATE_JSON`. JSON contains each pool's membership and remaining carts plus
the last checkpointed scheduler sequence. The table uses the existing
`STACK_LINES` storage engine (MyISAM in the supplied backup), and the same
service-name collation as `SERVICES.NAME`. It does not change any existing
engine, core table definition, or upstream `VERSION.DB` value. Database backups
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
Both command-line and graphical generation check readable/writable rotation
state before removing an existing log or its voice tracks.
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
264 intervening songs and 162 imaging selections. Further cases cover title
and artist windows after maintenance/restart, multiple rotations with imaging
between songs, and preservation of intentional copied log rows.

Five matched station-clock benchmarks measured medians of 11.233 seconds and
14,220 queries for the original, versus 2.121 seconds and 3,903 queries for this
implementation. A 30-night station-clock simulation generated 5,184 music
selections and used all 958 permitted music carts, each 3-8 times. Its median
repeat interval was 906 music selections; the shortest was 116. Across all
groups, scheduling restrictions forced 425 early reuses, plus four existing
rule-relaxation warnings. These are disposable local database tests, not a
measurement of the complete production cron job or on-air playback.
