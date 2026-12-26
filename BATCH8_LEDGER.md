# Batch 8: Freebuff compiler fixes

Progress: **1 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #863 | 4cb8912b2 | Honor IEEE default assertion type in assertion control tasks | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue863_assertoff_unique_if` cover `$assertoff` suppression and `$asserton` restoration of unique-if/unique-case violation reports plus `$assertkill`; baseline emitted the unique-if warning during `$assertoff`; updated `issue2873_violation_control` gold outputs to the IEEE 255 default assertion mask; focused legacy 14/14 and JSON 16/16 pass including assert-control neighbors; `ivl_target.h` unchanged; Fast Linux run `51925614745` job `160542796489` green on fix commit |

## Skipped

None yet.

## Fixes

Fixes #863

