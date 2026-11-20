# Baby, Baby scheduling investigation — October 21, 2026

## Finding

Amy Grant's **Baby, Baby**, cart **010513**, crossed an FGRA rotation
boundary between its Wednesday and Thursday original scheduler selections.
Thursday's selection was **not forced reuse**. Copied evening hours are
intentional and are outside this finding.

| Air log | Log time | Scheduler sequence | Selection |
| --- | --- | --- | --- |
| FGR-2026_10_21 | 10:28:40 | 9366 | Baby, Baby; 29 FGRA members waiting before selection, 28 afterward |
| FGR-2026_10_21 | 15:10:55 | 9485 | Crush — Jennifer Paige; final waiting FGRA member consumed |
| FGR-2026_10_21 | 15:23:50 | 9491 | O.P.P. — Naughty by Nature; first FGRA selection after refill to 430 members |
| FGR-2026_10_22 | 07:03:50 | 9793 | Baby, Baby; 84th FGRA draw of the new rotation |

The original selections are 20 hours, 35 minutes, 10 seconds apart on the
log. These are scheduled times, not measurements of actual playback spacing.
The logs were generated October 14 and October 15 respectively, one week
before their airdates.

## Original station reports

Read the retained cron output using `postqueue -j` and `postcat -q` over
the existing `rd` SSH account. No queued mail was sent, removed, or changed.

- Queue **284C144196**, October 14 at 08:05:09: the exception report explicitly
  identifies `FGR-2026_10_21`. It reports six rotation reuses at **13:51:00,
  14:10:55, 14:23:50, 14:36:40, 14:44:55, and 14:51:00**. None is Baby, Baby.
- Queue **74225441CA**, October 15 at 08:05:09: the cron subject is
  `rdlogmanager -g -s FGR -P -d 6`. Its body contains only `generate`;
  **no exception or rotation-reuse warning** was emitted. With this command's
  date offset, that invocation generated `FGR-2026_10_22`.
- The installed station package reports **4.5.0-cybercomp-5**.

The command-line generator prints the accumulated scheduling exceptions when
the report is nonempty (`rdlogmanager/logobject.cpp`). Forced reuse appends
`Rotation reuse: all unused songs are blocked by scheduling rules`
(`lib/rdevent_line.cpp`). Thus the October 15 cron output independently rules
out forced reuse for Thursday's Baby, Baby selection.

## Reconstruction and checks

Read the live Rivendell database without changing it, then worked on a local
snapshot of the surviving generated selections, retained scheduler history,
clock/event definitions, cart codes, and persistent rotation state.

- Reconstructed sequence order from log generation timestamps and original
  scheduler-source rows. The relevant suffix, beginning with the October 12
  regeneration of `FGR-2026_10_14` at sequence 7130, has no cart/sequence
  mismatches against retained history. Earlier October 17–19 logs contain
  27 mismatches and were not used as an exact historical replay.
- Replayed the 430-member FGRA pool, including consumption by overlapping
  pools and the rule that an empty pool refills at its next selection.
- Enumerated possible refill starting points rather than assuming the
  first surviving log began a rotation.
- Compared reconstructed forced reuses with all nine surviving morning cron
  reports for October 13–21. The replay matches the FGRA warning times in
  every report, including six warnings for October 21, seven for October 24,
  and 39 for October 27. October 27 has two additional warnings outside FGRA.
- Both report-consistent reconstructions covering Thursday place the boundary
  between the two Baby, Baby selections at **sequence 9491**.
- The replay finishes with exactly the live FGRA remaining set: **239 of 430
  members**. The live rotation checkpoint and history maximum both equal
  **13337**.
- As a separate check, at Thursday's selection 47 older songs with identical
  scheduler codes passed title and artist separation. The forced-reuse branch
  chooses the oldest allowed cart, so it could not have selected Baby, Baby
  instead of those older candidates.

This is a reconstruction corroborated by original exception reports and the
saved current bag, rather than a retained historical bag snapshot.

## Why the patch permits the short interval

`RDSchedRotation::select()` refills an empty bag with every current member.
It then randomly selects among allowed waiting members. It excludes the most
recent service selection when alternatives exist, but it does not apply an
elapsed-hours cooldown across rotation boundaries. A song near the end of
one rotation can therefore be drawn early in the next.

FGRA's separate title restriction is **411 scheduler entries**. Baby, Baby's
sequence numbers differ by **427**, with **426 intervening entries**: 264
music entries and 162 other scheduler entries. The previous selection had
therefore left the title-separation window. The earlier chat total of 461
intervening entries was an arithmetic error; the correct total is **426**.

The two conditions together explain this selection: the bag refilled, and
the independent title restriction no longer blocked Baby, Baby. The patch
does not guarantee a minimum number of hours between original selections.

No production logs, settings, rotation state, packages, or services were
changed during this investigation.
