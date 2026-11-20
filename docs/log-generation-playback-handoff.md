# Log generation, playback, and voicetrack work

## Approved constraints

- Base: Rivendell 4.5.0, `d81f7ea3`; integration branch `feature/log-generation-playback`.
- Requested downstream application version: `4.5.0-cybercomp`. The Debian
  package revision is `4.5.0-cybercomp-1`, targeting Linux Mint 22 amd64 using
  its Ubuntu 24.04 base. The user approved the additional local packaging and
  documentation build dependencies. A version change requires a clean rebuild
  because Automake does not invalidate objects when version compiler flags
  change. Packaging does not authorize installation on the station.
- The initial no-schema-change constraint now has two explicit exceptions.
  The user authorized the existing upstream 376-to-377 upgrade,
  which adds DROPBOXES.DROP_BOX_SCAN_COUNT and DROP_BOX_SCAN_INTERVAL. That
  upgrade has been applied only to disposable local test copies. The user then
  authorized one downstream table for persistent randomized rotations:
  `RDX_9F3A2D71_SCHED_ROTATION`. Its name contains no personal identifier and
  its engine must match existing `STACK_LINES`; no engine conversion is allowed.
  No other core schema changes or upstream database-version bump are authorized.
- No commits, push, or production deployment are authorized. The user approved
  installation of MariaDB server and JACK runtime dependencies in local WSL.
- Preserve the earlier Desktop checkout and its uncommitted changes.
- Initial implementation used GPT-5.6 Terra in separate worktrees. Astra then
  reviewed and corrected the integrated changes at the user's request.

## Work packets

### Scheduler

Use a generation-scoped context to load groups, clock rules, and service history
once; update history after successful writes. Preserve eligibility, title/artist
separation, and reported rule relaxation. Use a persistent shuffled bag per
service/group/required-code/permanent-exclusion combination, selecting uniformly among unused
allowed carts and refreshing only after the bag is empty. Persist progress in
the downstream table across nightly runs. A completed rotation must get a fresh
random order, rather than repeat the previous oldest-first sequence. Provide
deterministic test seeds without a new production CLI option. Regeneration
continues to count as another scheduling operation.

Do not port the older database random sort or recent-pool exclusion. Replace
repeated removal scans and repair service isolation in both OR_AFTER queries.
Retain each existing cart's latest history row plus the complete recent history
needed by every rule. Delete code rows only with their history row. Keep sequence
values monotonic and serialize same-service maintenance/generation with advisory
locks. Previously purged history is unrecoverable. See
`scheduler-randomized-rotation.md` for state, recovery, and upgrade details.

Test several complete 2,000-cart rotations for no within-round repeats and
different ordering, including restart/maintenance
continuity, overlapping pools, newly eligible carts, duplicate titles, empty and
single-cart pools, exhausted rules, service isolation, contention, and failures.
Benchmark five identical baseline/repaired runs and report median runtime, query
counts, coverage, and repeat intervals. Station runtime (~2 minutes) is not yet
profiled. Songs excluded by clocks are distinct from eligible songs passed over.

### Playback and CAE

Skip unrecorded track markers and unavailable/expired audio without stopping the
current song. Resolve the next valid entry before selecting PLAY/SEGUE; retain
STOP and hard-time boundaries and macro/chain behavior. Avoid synthetic successful
play events for failed audio.

Prepare the destination before changing current audio. Correct LP response
comparison and success handling, preserving the wire protocol. Commit log
transitions only after matching successful load confirmation. Associate pending
requests with serial and entry identity; cancel on stop, selection changes, and
log replacement; reject stale and duplicate replies. Rejection, disconnect, and
five-second load timeout release pending resources and report failure without
stopping current audio or consuming the remaining log.

PLAY must reach the outgoing configured audio end without overlapping the next
entry. A segue marker alone must not truncate it. Preserve tracker and sound
panel behavior when changing shared decks. Correct the missing manual-segue
duration assignment. Test all transition types, consecutive missing entries,
end-of-log, hard times, manual starts, LiveAssist, pause/resume, macros, chains,
log replacement, and controlled success/failure/delay/stale/duplicate CAE replies.

### Voicetrack cutoff

User confirms the raw recording retains complete speech, but preview and on-air
playback abruptly chop the ending near the incoming song's post. Reproduce all
three workflows: Hit Post, dragging tracks into position, and recording past the
post then pressing Stop without Hit Post. Do not assume manual voice trimming or
music masking explains the symptom.

Trace raw duration, CAE-reported recording duration, cut/log endpoints, segue and
fade markers before/after edits and save/reload, and every stop/fade command.
Examine Hit Post's mixed absolute/relative arithmetic and shared deck timers.
Reproduce speech ending before, at, and after the post. Add a failing regression
before repairing the proven cause. Post crossing itself must not truncate voice;
preserve intentional endpoints, explicit operator stops, and hard-time behavior.
Do not globally extend cuts to raw EOF or disable legitimate transitions. If the
reported symptom cannot be reproduced, mark it unresolved rather than claiming
that a related arithmetic correction fixes it.

Later clarification: this occurs most often in RDAirPlay running unattended in
Auto. The usual workflow is recording, Save/Next, and sometimes dragging tracks;
Hit Post is rarely used. Prioritize the saved transition and automatic playback
path, with manual starts as a separate case.

## Validation environment and evidence

- WSL Ubuntu 24.04 is available with g++, autotools, MariaDB and Qt 5.15.13.
- Isolated baseline source/build:
  `/root/.cache/rivendell-log-generation-validation/baseline`.
- Linux artifacts: `/root/.cache/rivendell-log-generation-validation/artifacts`.
- The original temporary baseline directory disappeared after its successful
  library build. The baseline was rebuilt in the durable directory above.
- A socket-only local MariaDB instance contains an untouched schema-376 restore
  named `production_fixture` and independent test copies. No station services
  or production database are accessed. Keep the user-supplied SQL backup and
  private fixture dumps out of Git commits and published artifacts.
- Ubuntu compilation and deterministic tests do not establish Linux Mint,
  physical audio hardware, or on-air qualification.
- Compare database schema before/after any isolated database tests; any schema
  difference beyond the explicitly approved upstream upgrade and the single
  downstream rotation table fails acceptance.
  Snapshot schema 377 before running the changed behavior. Use only disposable
  test databases.
- Required final evidence: affected application builds, permanent regression
  results, scheduler measurements, and captured real CAE voice/music output.

## Operator explanation

Manual Segue is overlap for an operator-started log event. Forced Segue is overlap
for a hard-time start. Ordinary automatic SEGUE uses the outgoing cut/log markers.
PLAY normally waits for the outgoing configured audio end. Dropbox Segue Length
creates import markers; it is not a universal playback overlap setting.

- **Manual Segue** (RDAdmin > station > RDAirPlay, milliseconds): when the
  operator starts the next event in Auto/LiveAssist, this supplies the outgoing
  event's transition duration. For example, 2,000 allows a two-second tail while
  the new event starts. The existing code read this value but discarded it;
  the patch assigns it. Fade behavior also depends on the outgoing markers/gain.
- **Forced Segue** (same screen, milliseconds): duration used when a hard-time
  event forces a transition while audio is still running. Zero requests an
  immediate PLAY transition; a positive value allows that much outgoing tail.
- **Automatic SEGUE**: the next event starts at the outgoing segue-start marker;
  the outgoing segue-end marker determines the tail. Changing Manual Segue does
  not move these markers. A following PLAY waits for the outgoing configured
  end point instead; a STOP boundary holds automatic progression.
- **Dropbox Segue Length**: without level-based detection, an imported cut gets
  a segue start that many milliseconds before its end (clamped to its start),
  and a segue end at its end. With level-based detection, detection supplies the
  segue start and the length limits the tail, capped at the cut end. This writes
  import markers; changing it does not rewrite existing library cuts.

## Status

Changes from the three isolated worktrees are integrated into the uncommitted
`feature/log-generation-playback` branch. No production qualification is claimed.

- Built the shared library, rdalsa, rdlogmanager, rdairplay, rdlogedit, rdpanel,
  caed, rddbmgr, and the current rdmaint in local Ubuntu 24.04.
- Passed `voicetrack_transition_test`, `rdcae_protocol_test`, and
  `rdlogplay_load_gate_test`. Playback coverage includes actual successful start,
  failed/rejected/timed-out loads preserving the running deck, cancellation,
  stale replies, STOP/hard boundaries, due hard-time starts through metadata,
  and shared-deck versus log-owned segue-end behavior.
- Passed `scheduler_rotation_test` and `scheduler_generation_test`: three
  complete 2,000-cart rotations each use all 2,000 carts once and reshuffle
  subsequent rounds. Actual process-context restarts and maintenance occur
  partway through later rounds. Coverage includes permanent exclusions,
  service isolation, deterministic seeds, lost/contended/wrong-service locks,
  duplicate inserts, exact-ID MyISAM compensation, denied parent deletion,
  retention continuity, and 501 deletions across two maintenance batches.
  Prepared-state replay, denied checkpoint writes, missing/duplicate recovery
  sequences, unsupported formats, and checkpoints ahead of history are tested.
  Unreadable state preserves an existing log; explicit service removal cleans
  up state after deleting its history. Final regression/migration evidence:
  `artifacts/rotation-20260926_211318` in the isolated WSL validation directory.
- Five matched one-day FGR benchmarks (2026-09-28) on fresh schema-377 copies:
  baseline median 11,233 ms / 14,220 queries; persistent-shuffle implementation
  median 2,121 ms / 3,903 queries. Both generated 96 music selections, 96 distinct
  carts, and zero rule warnings. This is about 5.3 times faster locally, with
  73% fewer queries. It exercises RDClock/RDEvent generation, not the entire
  station cron workflow. Final measured milliseconds: 2121, 2134, 2076, 1919,
  2270. Evidence: `artifacts/rotation-benchmark-20260926_210906` in the isolated
  WSL validation directory.
- A 30-night simulation using actual station clocks and a new seeded generation
  context each night produced 5,184 music selections and covered all 958
  currently permitted MUSIC carts. Each appeared 3-8 times; the minimum repeat
  interval was 116 music selections and the median was 906 (not elapsed time).
  Across all scheduled groups, reports contained 425 forced-rotation reuses
  and four existing rule-relaxation warnings. Restrictions still constrain
  repeat spacing; these figures do not claim no repeats or station qualification.
  The final state has one pool per music category, shared across clocks with
  irrelevant differences in their exclusion rules. The simulation retains
  history; separate regressions cover real maintenance during a rotation.
- Both cleanup review patches are integrated and their superseded patch files
  removed. Cleanup now deletes only selected/owned parents first, confirms global
  ID absence, then removes their codes. Failed parent deletion preserves codes;
  an interrupted child cleanup can leave orphan codes, which are reported.
  Advisory locks are checked without reconnecting and must match the service.
  No crash-atomic guarantee is possible for these MyISAM multi-table writes.
  Upstream generation did not use transactions; the intermediate transaction
  calls would not have rolled these MyISAM writes back.
- Real CAE/JACK PCM capture now works. Six saved-and-reloaded audio cases passed:
  voice ends before, at, and 1.5 seconds after the incoming song's post through
  both the actual tracker segue controller and RDLogPlay. The earlier silent
  capture was inconclusive; use the current evidence in
  `docs/voicetrack-cutoff-investigation.md` and `artifacts/audio/post-review-05`.
  This does not yet reproduce the user's normal recording/Save/Next cutoff.
- An additional unattended Auto capture passed with three overlapping decks,
  alternating output ports, and a log refresh during playback. The same case
  passed against the unchanged baseline playback library. Both preserve roughly
  1.5 seconds of speech beyond the post; the station symptom remains unresolved.
- Extended the audio harness through actual recording, starting the incoming
  song, Save/Next, saved-marker reload, tracker preview, and unattended Auto.
  Coverage now includes a 30-second recording, a saved incoming-track drag, and
  speech ending just beyond the incoming post. The current branch preserves
  speech beyond the post in all four cases; the near-post case differs from raw
  duration by 70 ms within the 150 ms test tolerance. See the investigation doc
  for measured values and fixture limitations. The station is confirmed to run
  v4.4.1, which predates upstream truncation fixes already in this 4.5.0 base.
  A separate build of the original v4.4.1 library and CAE, using schema-376
  disposable copies, also passed both short and 30-second recording/Save/Next
  Auto cases. Voice remained audible 1.576 and 2.256 seconds beyond the post.
  No post-cutoff fix is claimed; the station symptom remains unresolved. An
  affected voice WAV and contemporaneous retained cut/log records are needed
  because the supplied backup lacks the source-Tracker cuts for comparison.
- Fixed an independently reproduced negative effective-length calculation when
  a log start override inherits its end from the cut. Both load paths now resolve
  start and end markers before subtracting. Regressions cover either one-sided
  override. This does not establish the post-cutoff cause.
- The only new downstream table is `RDX_9F3A2D71_SCHED_ROTATION`, using the same
  engine as `STACK_LINES` (MyISAM here). Fresh-clone migration is idempotent and
  the downstream orphan checker recognizes the table. Core schema changes are
  limited to the approved upstream 376-to-377 DROPBOXES changes. Tests leave
  their migrated schema unchanged, ignoring auto-increment counters. The
  original restore remains 376; the existing playback fixture remains 377.
- The original SQL backup SHA256 remains
  `BFD7701D2CC6113548E0246CFED999E14BEE71512ABD6A1B6D4A17DFC797B4AB`.

### Restored station findings

- MUSIC contains 1,809 carts. Active FGR music events require FGRA, FGRB, or
  FGRC, admitting 430, 339, and 195 carts respectively. Another 845 MUSIC carts
  lack all three codes; fairer selection cannot make those carts eligible.
  Six admitted carts have the prohibited `Halloween` code, leaving 427, 338,
  and 193 currently allowed in those pools, or 958 total.
- FGR history contains 411 rows covering 297 distinct carts; the other service
  has no retained history. Existing maintenance's largest title/artist window
  is 411, explaining the retained-history limit. Clock rules also include
  windows as large as MAX_ROW + MIN_WAIT = 1,001.
- LOG_LINES, STACK_LINES, and STACK_SCHED_CODES use MyISAM in this backup.
  Transaction rollback cannot be assumed to undo partial writes to these tables.
- These are observations from the supplied backup, not live station measurements.
