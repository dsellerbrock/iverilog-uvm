# Batch 7: Freebuff compiler fixes

Progress: **2 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4600 | d731fb2f3 | Remove hidden class-property member callbacks on monitor cancel | verified |
| 2 | #4604 | 96ba9d835 | Format and monitor enum, aggregate and virtual-interface array values | verified |

## Tested scope

- New paired 2017/2023 regression `issue4600_virtual_interface_monitor_cancel` passed locally and on Fast Linux run `51683908226` for `d731fb2f3`; it checks `$monitor` replacement does not keep a virtual-interface member callback alive and `$fmonitor`/`$fclose` file output has no extra line after a later member write.
- New paired 2017/2023 regression `issue4604_display_monitor_types` failed before the fix (wrong `$display` output for enum/packed struct/union/packed array, dead `$monitor` for enum/time/struct net/packed array, `%p` null for virtual-interface array elements) and passed after locally in both modes and on Fast Linux run `51689207901` for `96ba9d835`; it also checks same-instance monitor suppression and class virtual-interface member formatting.
- Focused local runs of `issue4565`, `issue4566`, `issue4567`, `issue4570`, `issue4571`, `issue4572`, `issue4576`, `issue4577`, `issue4578`, `issue4591`, `issue4596`, and `issue4600` virtual-interface display/monitor regressions passed in both 2017 and 2023 on the fixed build (26 tests total with the new regression).

## Skipped

None yet.

## Fixes

Fixes #4600
Fixes #4604
