# Batch 7: Freebuff compiler fixes

Progress: **1 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4600 | d731fb2f3 | Remove hidden class-property member callbacks on monitor cancel | verified |

## Tested scope

- New paired 2017/2023 regression `issue4600_virtual_interface_monitor_cancel` passed locally and on Fast Linux run `51683908226` for `d731fb2f3`; it checks `$monitor` replacement does not keep a virtual-interface member callback alive and `$fmonitor`/`$fclose` file output has no extra line after a later member write.
- Focused local runs of `issue4566`, `issue4567`, `issue4570`, `issue4571`, and `issue4572` virtual-interface monitor regressions passed in both 2017 and 2023 on the fixed build.

## Skipped

None yet.

## Fixes

Fixes #4600
