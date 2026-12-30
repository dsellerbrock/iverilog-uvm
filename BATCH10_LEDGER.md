# Batch 10: Freebuff compiler fixes

Progress: **2 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4664 | c631e12f2 | Sample standalone covergroups on ref event lists | verified; rewrote every standalone covergroup clocking-event leaf that names a direct `ref` constructor formal onto the per-instance covergroup property, and lowered multi-leaf edge-qualified class-property event lists as independent one-shot waiters; added paired `-g2017`/`-g2023` legacy and JSON regressions `issue4664_covergroup_ref_event_or` checking each ref clock edge separately (`AFTER_B=50.0`, `AFTER_A=100.0`); baseline failed compilation with `Unable to bind wire/reg/memory 'a'`/`'b'` and skipped both events; focused legacy 8/8 and JSON 6/6 pass including `issue1411_covergroup_ref_event`, `issue4663_null_covergroup_get_coverage`, and `sv_covergroup_type_population`; nearby `sv_event_list` and `sv_class_event` legacy 32/32 and JSON 30/30 pass; `ivl_target.h` unchanged; Fast Linux run `52836727529` job `163559807691` green on fix head `c631e12f2` |
| 2 | #4665 | dc6b524ca | Guard null covergroup handles in ref event sampling | verified; guarded each standalone covergroup `ref`-formal clocking-event leaf with a non-null handle test so a null instance handle yields zero until the handle is assigned and the handle change retargets the observer to the bound ref; added paired `-g2017`/`-g2023` legacy and JSON regressions `issue4665_covergroup_ref_function_new` for covergroup instances created inside a function (`two instances 1`, `coverage 50.0 50.0`); baseline failed at time 0 with `error: null class handle dereference in event expression` and exit 1; focused legacy 53/53 and JSON 50/50 pass including `issue4664_covergroup_ref_event_or`, `issue1411_covergroup_ref_event`, `sv_event_list`, `sv_class_event`, `sv_covergroup_class_event`, and null-dereference negatives `sv_selected_vif_edge_null_*` and `sv_whole_function_event_null_*`; `ivl_target.h` unchanged; Fast Linux run `52839802245` job `163570418110` green on fix head `dc6b524ca` |

## Skipped

None yet.

## Fixes

Fixes #4664
Fixes #4665
