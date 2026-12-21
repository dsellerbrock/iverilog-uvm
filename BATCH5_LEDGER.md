# Batch 5: Freebuff compiler fixes

Progress: **9 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #3889 | ef9b5f874 | Preserve fixed-array associative property layout in %p | verified: new paired -g2017/-g2023 legacy and JSON regression `issue3889_fixed_prop_layout` fails on parent and passes on the fix; nearby legacy and JSON `issue3185_signed_queue`, `issue3888_fixed_array_map_p`, and `issue3890_class_fixed_assoc_p` pass; Fast Linux green on `ef9b5f874` |
| 2 | #3421 | 3bb4ebcf5 | Resolve configured library interface port types | verified: new paired -g2017/-g2023 legacy and JSON regression `issue3421_2017`/`issue3421_2023` fails on parent (interface port mismatch) and passes on the fix with expected output `16`; nearby legacy `issue4114_2017`/`issue4114_2023`/`issue4114_rev_*` and JSON `issue4114_*` plus `c33_config_*`/`c33_libmap_*` pass; Fast Linux green on `3bb4ebcf5` |
| 3 | #4004 | 3ca2929e9 | Report labeled concurrent assertion source range from label | verified: updated source-range regressions `issue3092_source_range_2017`/`issue3092_source_range_2023` in VPI legacy and JSON fail on parent and pass on the fix with label start line/column and a label on a separate line; nearby legacy and JSON `issue3421_2017`/`issue3421_2023` pass; Fast Linux green on `3ca2929e9` |
| 4 | #4005 | 2807b58a0 | Report simple immediate assertion source ranges | verified: new paired -g2017/-g2023 VPI legacy and JSON regression `issue4005_immediate_source_range_2017`/`issue4005_immediate_source_range_2023` fails on parent (range queries return keyword start or undefined) and passes on fix with expected type/file/line and exact label start/end coordinates including a label in a nested action; nearby legacy VPI `issue1590_immediate_assertion_callbacks_2017`, `sv_assert_cover_api_2017`/`2023`, `issue1179_immediate_cover_api_2017`/`2023`, `issue3092_source_range_2017`/`2023` and JSON `issue1590_immediate_assertion_callbacks_2017`/`2023`, `sv_assert_cover_api_2017`/`2023`, `issue1179_immediate_cover_api_2017`/`2023`, `issue3092_source_range_2017`/`2023` pass; Fast Linux green on `2807b58a0` |
| 5 | #4006 | 7dbfd4e2a | Expose deferred assertion source ranges | verified: new paired -g2017/-g2023 VPI legacy and JSON regression `issue4006_deferred_source_range_2017`/`issue4006_deferred_source_range_2023` fails on parent (deferred handles return undefined ranges) and passes on the fix with count=3 one handle per statement, keyword line for `vpiLineNo`, exact label start/end coordinates for a labeled observed assertion with a multiline action, a final assertion, and a deferred cover, plus positional action argument output and ordering; nearby legacy VPI `issue445_deferred_vpi_2017`/`2023`, `issue3092_source_range_2017`/`2023`, `issue4005_immediate_source_range_2017`/`2023` and JSON `issue3086_final_deferred_queue_*`, `issue3162_deferred_fork_*`, `issue3210_deferred_task_*`, `issue442_deferred_*`, `issue443_deferred_cover_count_*`, `issue445_deferred_vpi_*`, `sv_deferred_final_user_task*`, `sv_deferred_observed_task*`, `issue4005_immediate_source_range_*` pass; Fast Linux green on `7dbfd4e2a` |
| 6 | #4538 | b41a2ee75 | Keep checker actual syntax kinds and leading clocks | verified: new paired -g2017/-g2023 legacy and JSON regressions `issue4538_checker_inline_actuals` and `issue4538_checker_sequence_property_actual` fail on the parent build (inline sequence actuals on property/untyped formals lose their clock, `#-#`/`#=#` are accepted as sequence actuals, `within` is rejected, and `.max($)` fails) and pass on the fix with named `$`, `within`, property/untyped whole formals, multiclocked inline actual clock preservation, and `#-#`/`#=#` rejection; 88 legacy and 134 JSON checker/SVA neighbor tests pass; Fast Linux green on `b41a2ee75` |
| 7 | #4539 | e4b90e51f | Restrict package checker re-exports and bind resolution | verified: new paired -g2017/-g2023 legacy and JSON regressions `issue4539_parse`, `issue4539_elaboration`, `issue4539_bind_visibility`, and `issue4539_contained_bind_root` fail on the parent build for wildcard-export leakage, use-before-import in checker bodies, package checker body visibility of caller checkers, explicit-plus-wildcard imports, checker/non-checker wildcard ambiguity and local shadowing, and same-named UDP bind rejection (the contained-bind root regression already passes on the current parent because item 2 was repaired on main in `9427f9722`) and all pass on the fix; updated `issue4305_package_checkers` re-export fixtures to import their checker explicitly and all 6 #4305 legacy/JSON tests pass; 197 legacy and 174 JSON package/checker/bind neighbor tests pass; Fast Linux green on `e4b90e51f` |
| 8 | #4100 | 0ca941db8 | Expose VPI sequence declarations inside named clocking blocks | verified: new paired -g2017/-g2023 VPI legacy and JSON regression `issue4100_clocking_sequences_2017`/`issue4100_clocking_sequences_2023` fails on parent (the named clocking owner exists but its sequence child is missing) and passes on fix with basename, exact full path, parent/scope relations, distinct per-instance and enclosing-namespace handles, absolute and relative lookup, typed clocking iteration, generated named clocking sequence, anonymous-block child iteration, and null lookup for absent, unnamed-key, wrong-block, and enclosing-scope leaks; nearby legacy VPI `issue4099_sequence_decls_2017`/`2023`, `issue4079_clocking_vpi_2017`/`2023` and JSON `issue4092_clocking_property_*`, `issue4099_sequence_decls_*`, `issue4079_clocking_vpi_*`, `issue917_clocking_sva_*` pass; `ci/check-def-exports.py` passes; Fast Linux green on `0ca941db8` |
| 9 | #3892 | 7f84ef821 | Expose VPI NBA repeat controls | verified: new paired -g2017/-g2023 VPI legacy and JSON regression `issue3892_vpi_nba_repeat_2017`/`issue3892_vpi_nba_repeat_2023` fails on parent (reported NBA repeat and event-control source locations are null/undefined) and passes on fix with stable repeat and null-body event-control handles, lexical task/block scopes, typed signed/four-state/live/array/cast count expressions, explicit counts 0 and 1, plain and event-only NBA controls without repeat handles, synthesized clocking-drive exclusion, and one compile-time helper call with no runtime evaluation; nearby legacy VPI and JSON `issue3047_vpi_assignment_repeat_control_2017`/`2023`, `issue3872_vpi_while_condition_2017`/`2023`, and `issue3873_vpi_if_condition_2017`/`2023` pass; `ci/check-def-exports.py` passes; Fast Linux green on `7f84ef821` |

## Skipped
- None yet.

## Fixes
- Fixes #3889
- Fixes #3421
- Fixes #4004
- Fixes #4005
- Fixes #4006
- Fixes #4538
- Fixes #4539
- Fixes #4100
- Fixes #3892

## Main health

- Main head `5ac6c0717`: batch 4 PR #4528 merged with a merge commit. Full `test` run `50727601046` passed on tested tree `a7deac2edf4e4fa9e2b6297238dcc985dc6d52b1`, which matches the merge commit tree. Main push test run `50757825918` passed on main head `5ac6c0717` (all jobs green); the newer scheduled `test` run `50778880812` on the same head was still in progress at this update. Fast Linux runs only on pull requests and has no check on main.
