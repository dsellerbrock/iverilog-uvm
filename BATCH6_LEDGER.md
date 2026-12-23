# Batch 6: Freebuff compiler fixes

Progress: **5 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4549 | 0bcb29971 | Expose labeled expect process roots and folded action statements | verified: new paired -g2017/-g2023 VPI legacy and JSON regression `issue4549_vpi_expect_2017`/`issue4549_vpi_expect_2023` fails on the parent build (labeled `expect` processes directly under `initial`/`always` have null `vpiStmt` roots, the labeled `begin` loses its source `vpiBegin`, and a folded `if (0)` expect action disappears without `-m`) and passes on the fix with labeled/unlabeled direct and begin expect process roots, preserved conditional action, and simulated outputs `ok1`-`ok5`; nearby legacy VPI `issue3901_vpi_expect_2017`/`2023`, `issue4548_vpi_repeat_2017`/`2023` and JSON `issue3901_vpi_expect_2017`/`2023`, `issue4205_vpi_process_stmt_roots_2017`/`2023` pass; Fast Linux green on `0bcb29971` |
| 2 | #4550 | e1e6a5860 | Preserve standard source graph operators and operands | verified: new paired -g2017/-g2023 VPI legacy and JSON regression `issue4550_source_graph_2017`/`issue4550_source_graph_2023` fails on the parent build (Annex M opcode macros are absent and source graphs emit private/zero operator codes) and passes on the fix for `|->`/`|=>`, `#-#`/`#=#`, `and`, `intersect`, `within`, `throughout`, `until`, `[->2]`, `[=2]`, named properties, repetition bounds as operands, and two-operand `throughout`; nearby legacy VPI `issue3903_source_delay_2017`/`2023`, `issue4548_vpi_repeat_2017`/`2023`, `issue4549_vpi_expect_2017`/`2023` and JSON `issue3903`, `issue3904`, `issue4534`, `issue4548`, `issue4549` 2017/2023 pass; Fast Linux green on `e1e6a5860` |

| 3 | #4553 | 50418a699 | Accept typed assignment patterns for nested fixed-array typedefs | verified: new paired -g2017/-g2023 legacy and JSON regression `issue4553_nested_typedef_typed_pattern_2017`/`issue4553_nested_typedef_typed_pattern_2023` fails on the parent build (a `mat_t` typedef of `row_t` rejects `mat_t'{ '{1,2}, '{3,4} }` with "cannot be implicitly cast to the target type" for both declaration initialization and procedural assignment because the declaration type is flattened while the typedef alias is nested in `netuarray_t::test_equivalence`) and passes on the fix for declaration and procedural assignments, printing `PASSED`; nearby legacy `sv_uarray_slice_pattern_assign`, `sv_uarray_nb_pattern`, `sv_ap_uarray1` and JSON 81-test `uarray`/issue4553 subset (including `sv_ap_uarray1`-`6`, `sv_uarray_equality_untyped_pattern_fail` 2017/2023, `sv_uarray_nested_function_return` 2017/2023 and shape-fail variants, `sv_uarray_slice_*`, `sv_uarray_runtime_slice_write_*`, `synth_uarray_*`) pass; Fast Linux green on `50418a699` (run 51262919593) |

| 4 | #4554 | 2ad12a2f4 | Support typed assignment-pattern operands in fixed-array equality | verified: new paired -g2017/-g2023 legacy and JSON regression `issue4554_typed_pattern_equality_2017`/`issue4554_typed_pattern_equality_2023` fails on the parent build (typed assignment-pattern operands in fixed unpacked-array equality are rejected with "a fixed unpacked array or slice may only be compared with a compatible array or slice") and passes on the fix for `==`, `!=`, `===`, `!==` with 1D ascending/descending arrays, slices, opposite-direction ranges, nested 2D typedef arrays, pattern-on-left, pattern-pattern, and x case equality, printing `PASSED`; nearby legacy 79-test uarray/equality subset (including `issue4553_nested_typedef_typed_pattern` 2017/2023, `sv_uarray_equality_untyped_pattern_fail` 2017/2023, `sv_uarray_slice_pattern_assign`, `sv_uarray_nb_pattern`, `sv_ap_uarray1`) and JSON 83-test uarray/issue4553/issue4554 subset pass; Fast Linux green on `2ad12a2f4` (run 51283384108) |
| 5 | #4555 | 6073b755d | Count nested unpacked dimensions for const-ref actuals | verified: new paired -g2017/-g2023 legacy and JSON regression `issue4555_const_ref_nested_array_2017`/`issue4555_const_ref_nested_array_2023` fails on the parent build (const-ref actuals selecting elements of a typedef'd fixed array or descending fixed array are rejected with "A const ref actual must be a variable, class property, or unpacked member or element") and passes on the fix for `cid(a[1])`, `cid(desc[2])`, `cid(d[0][1])`, and `cid(rows[0][2])`, printing `PASSED`; packed bit selects still reject with the same const-ref error; nearby legacy 35-test const-ref/ref-argument subset and JSON 43-test const-ref/ref-argument/issue4555/issue2406 subset pass; Fast Linux green on `6073b755d` (run 51287704373) |

## Skipped

## Fixes
- Fixes #4549
- Fixes #4550
- Fixes #4553
- Fixes #4554
- Fixes #4555
