# Batch 11: Freebuff compiler fixes

Progress: **1 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4068 | 451a31a61 | Report declared struct and union type names in vpi_get_str | verified; made `vpi_get_str(vpiType)` use the same public `get_vpi_type_code()` mapping as `vpi_get(vpiType)` instead of bypassing it through storage `get_type_code()`, so packed struct and union variables/nets report `vpiStructVar`/`vpiStructNet`/`vpiUnionVar`/`vpiUnionNet` type names; added paired `-g2017`/`-g2023` legacy and JSON VPI regressions `issue4068_struct_net_type_strings` with baseline all five string checks failing (`top.p type=618 name=vpiReg`, `top.u type=619 name=vpiReg`, `top.pn`/`top.pn2 type=683 name=vpiNet`, `top.pun type=525 name=vpiNet`) and the fixed test passing in both editions; focused legacy VPI 11/11 and focused JSON 16/16 pass including nearby `issue3578_struct_net`, `issue4070_struct_nettype_vpi`, `issue4071_soft_union_net`, `issue4071_tagged_union_net`, and `issue1281_vpi_memory_types`; `ivl_target.h` unchanged; Fast Linux run `53237122635` job `164863637586` green on fix head `451a31a61` |

## Skipped

None yet.

## Fixes

Fixes #4068
