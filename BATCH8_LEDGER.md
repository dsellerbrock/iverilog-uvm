# Batch 8: Freebuff compiler fixes

Progress: **2 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #863 | 4cb8912b2 | Honor IEEE default assertion type in assertion control tasks | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue863_assertoff_unique_if` cover `$assertoff` suppression and `$asserton` restoration of unique-if/unique-case violation reports plus `$assertkill`; baseline emitted the unique-if warning during `$assertoff`; updated `issue2873_violation_control` gold outputs to the IEEE 255 default assertion mask; focused legacy 14/14 and JSON 16/16 pass including assert-control neighbors; `ivl_target.h` unchanged; Fast Linux run `51925614745` job `160542796489` green on fix commit |

| 2 | #3688 | 40c465aaa | Wake parked @(event.triggered) waiters on the next trigger | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue3688_event_triggered_always` cover `always @(e.triggered)` and an automatic event loop re-arming inside a trigger slot, and the existing expiration regression now checks that end-of-slot expiration does not wake the parked waiter while the next t=3 trigger does; baseline exposed `transitions=1` and automatic `changes=1`; after the fix focused legacy 22/22 and JSON 10/10 pass including named-event/#3826 neighbors; `ivl_target.h` unchanged; Fast Linux run `51928310535` job `160551330738` green on fix commit |

| 3 | #4083 | cd097d64e | Sample nested named block events and emit end samples on normal loop jumps | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue4083_nested_block_events` cover exact `outer.inner` hierarchical selection among same-named nested blocks, distinct begin/end values, repeated entry with at_least=2, self-disable and second-process disable suppression, break/continue leaving monitored blocks, and a mixed task/nested-block event list; baseline failed `@@(begin outer.inner ...)` as a class-method target and rejected break/continue blocks with unsupported block-event sampling; after the fix focused legacy 10/10 and JSON 10/10 pass including #3620/#4082/#625/#4085 block-event neighbors; `ivl_target.h` unchanged; Fast Linux run `51934575121` job `160571100295` green on fix commit |

## Skipped

None yet.

## Fixes

Fixes #863
Fixes #3688
Fixes #4083

