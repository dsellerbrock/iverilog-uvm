# Batch 6: Freebuff compiler fixes

Progress: **3 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4549 | 0bcb29971 | Expose labeled expect process roots and folded action statements | verified: new paired -g2017/-g2023 VPI legacy and JSON regression `issue4549_vpi_expect_2017`/`issue4549_vpi_expect_2023` fails on the parent build (labeled `expect` processes directly under `initial`/`always` have null `vpiStmt` roots, the labeled `begin` loses its source `vpiBegin`, and a folded `if (0)` expect action disappears without `-m`) and passes on the fix with labeled/unlabeled direct and begin expect process roots, preserved conditional action, and simulated outputs `ok1`-`ok5`; nearby legacy VPI `issue3901_vpi_expect_2017`/`2023`, `issue4548_vpi_repeat_2017`/`2023` and JSON `issue3901_vpi_expect_2017`/`2023`, `issue4205_vpi_process_stmt_roots_2017`/`2023` pass; Fast Linux green on `0bcb29971` |
| 2 | #4550 | e1e6a5860 | Preserve standard source graph operators and operands | verified: new paired -g2017/-g2023 VPI legacy and JSON regression `issue4550_source_graph_2017`/`issue4550_source_graph_2023` fails on the parent build (Annex M opcode macros are absent and source graphs emit private/zero operator codes) and passes on the fix for `|->`/`|=>`, `#-#`/`#=#`, `and`, `intersect`, `within`, `throughout`, `until`, `[->2]`, `[=2]`, named properties, repetition bounds as operands, and two-operand `throughout`; nearby legacy VPI `issue3903_source_delay_2017`/`2023`, `issue4548_vpi_repeat_2017`/`2023`, `issue4549_vpi_expect_2017`/`2023` and JSON `issue3903`, `issue3904`, `issue4534`, `issue4548`, `issue4549` 2017/2023 pass; Fast Linux green on `e1e6a5860` |

| 3 | #4553 | 50418a699 | Accept typed assignment patterns for nested fixed-array typedefs | verified: new paired -g2017/-g2023 legacy and JSON regression `issue4553_nested_typedef_typed_pattern_2017`/`issue4553_nested_typedef_typed_pattern_2023` fails on the parent build (a `mat_t` typedef of `row_t` rejects `mat_t'{ '{1,2}, '{3,4} }` with "cannot be implicitly cast to the target type" for both declaration initialization and procedural assignment because the declaration type is flattened while the typedef alias is nested in `netuarray_t::test_equivalence`) and passes on the fix for declaration and procedural assignments, printing `PASSED`; nearby legacy `sv_uarray_slice_pattern_assign`, `sv_uarray_nb_pattern`, `sv_ap_uarray1` and JSON 81-test `uarray`/issue4553 subset (including `sv_ap_uarray1`-`6`, `sv_uarray_equality_untyped_pattern_fail` 2017/2023, `sv_uarray_nested_function_return` 2017/2023 and shape-fail variants, `sv_uarray_slice_*`, `sv_uarray_runtime_slice_write_*`, `synth_uarray_*`) pass; Fast Linux green on `50418a699` (run 51262919593) |

## Skipped

## Fixes
- Fixes #4549
- Fixes #4550
- Fixes #4553
