# Batch 10: Freebuff compiler fixes

Progress: **1 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4664 | c631e12f2 | Sample standalone covergroups on ref event lists | verified; rewrote every standalone covergroup clocking-event leaf that names a direct `ref` constructor formal onto the per-instance covergroup property, and lowered multi-leaf edge-qualified class-property event lists as independent one-shot waiters; added paired `-g2017`/`-g2023` legacy and JSON regressions `issue4664_covergroup_ref_event_or` checking each ref clock edge separately (`AFTER_B=50.0`, `AFTER_A=100.0`); baseline failed compilation with `Unable to bind wire/reg/memory 'a'`/`'b'` and skipped both events; focused legacy 8/8 and JSON 6/6 pass including `issue1411_covergroup_ref_event`, `issue4663_null_covergroup_get_coverage`, and `sv_covergroup_type_population`; nearby `sv_event_list` and `sv_class_event` legacy 32/32 and JSON 30/30 pass; `ivl_target.h` unchanged; Fast Linux run `52836727529` job `163559807691` green on fix head `c631e12f2` |

## Skipped

None yet.

## Fixes

Fixes #4664
