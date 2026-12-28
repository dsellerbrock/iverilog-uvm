# Batch 9: Freebuff compiler fixes

Progress: **1 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4660 | c287c5a15 | Start `@sequence` attempts before the wait begins | verified; removed the wait-time `active` gate so the lowered sequence assertion runs from time zero and the private endpoint event wakes processes already waiting; updated `sv_sva_sequence_event` to expect the late wait at 35 and added paired `-g2017`/`-g2023` legacy and JSON regressions `issue4660_sequence_event_wait` covering two late waiters and a repeated wait; baseline printed `late 45` and `again 65`; focused legacy 14/14 and JSON 16/16 pass including sequence-event neighbors `issue4379`, `issue4380`, `issue708`, and `sv_sva_sequence_event`; `ivl_target.h` unchanged; Fast Linux run `52203056404` job `161429091105` green on fix head `ed8a7e3f2` |

## Skipped

None yet.

## Fixes

Fixes #4660
