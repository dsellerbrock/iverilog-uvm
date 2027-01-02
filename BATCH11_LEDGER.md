# Batch 11: Freebuff compiler fixes

Progress: **3 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4068 | 451a31a61 | Report declared struct and union type names in vpi_get_str | verified; made `vpi_get_str(vpiType)` use the same public `get_vpi_type_code()` mapping as `vpi_get(vpiType)` instead of bypassing it through storage `get_type_code()`, so packed struct and union variables/nets report `vpiStructVar`/`vpiStructNet`/`vpiUnionVar`/`vpiUnionNet` type names; added paired `-g2017`/`-g2023` legacy and JSON VPI regressions `issue4068_struct_net_type_strings` with baseline all five string checks failing (`top.p type=618 name=vpiReg`, `top.u type=619 name=vpiReg`, `top.pn`/`top.pn2 type=683 name=vpiNet`, `top.pun type=525 name=vpiNet`) and the fixed test passing in both editions; focused legacy VPI 11/11 and focused JSON 16/16 pass including nearby `issue3578_struct_net`, `issue4070_struct_nettype_vpi`, `issue4071_soft_union_net`, `issue4071_tagged_union_net`, and `issue1281_vpi_memory_types`; `ivl_target.h` unchanged; Fast Linux run `53237122635` job `164863637586` green on fix head `451a31a61` |
| 2 | #4065 | bb55d523b | Support extension covergroup iff guards in sample() | verified; generated covergroup sample IR for extension coverpoint, cross, and bin iff guards from derived-class properties, emitted item/bin guard IR metadata in the vvp class target, deferred extension guard evaluation at sample sites, and evaluated guard IR in direct and base-handle runtime sample paths with X/Z treated as false; converted the existing `sv_covergroup_extension_iff_guards_2023` CE test into a self-checking positive direct/base-handle coverage regression and added the paired 2017 CE edition-gate legacy+JSON test `sv_covergroup_extension_iff_guards_2017`; baseline build failed with extension bin/cross guard sorries and caller-scope `d`/`en` bind errors, and the fixed regression passes; focused legacy 7/7 and JSON 9/9 plus nearby related legacy 46/46 and JSON 48/48 pass; `ivl_target.h` unchanged; Fast Linux run `53243092292` job green on fix head `bb55d523b` |
| 3 | #4064 | 23bfe9121 | Evaluate derived covergroup sample values in declaring class | verified; skipped caller-scope elaboration of extension coverpoint expressions and evaluated declaring-class sample IR in the runtime sampler with `covgrp_eval_sample_wide_ir`, preserving numeric, 96-bit wide, and 4-state values; converted existing `sv_covergroup_extension_4state_source_2023` from CE to a self-checking positive direct/base-handle/base-method regression and added the paired 2017 CE edition-gate test, plus paired new `issue4064_covergroup_extension_sample_values` regressions covering X/Z bins, expressions, 96-bit high bins, guards, named/default sample formals shadowing class members, base handles/methods, retained base cross overrides, and grandchild extensions; baseline failed binding `d` in caller scope (`Unable to bind wire/reg/memory 'd' in 'test'`) and the fixed tests pass; focused legacy 9/9 and JSON 9/9 plus nearby covergroup extension/inheritance legacy 46/46 and JSON 48/48 pass; `ivl_target.h` unchanged; Fast Linux run `53247113384` job `Fast Linux` green on fix head `23bfe9121` |
## Skipped

None yet.

## Fixes

Fixes #4068
Fixes #4065
Fixes #4064
