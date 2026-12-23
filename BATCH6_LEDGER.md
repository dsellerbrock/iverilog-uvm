# Batch 6: Freebuff compiler fixes

Progress: **1 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4549 | 0bcb29971 | Expose labeled expect process roots and folded action statements | verified: new paired -g2017/-g2023 VPI legacy and JSON regression `issue4549_vpi_expect_2017`/`issue4549_vpi_expect_2023` fails on the parent build (labeled `expect` processes directly under `initial`/`always` have null `vpiStmt` roots, the labeled `begin` loses its source `vpiBegin`, and a folded `if (0)` expect action disappears without `-m`) and passes on the fix with labeled/unlabeled direct and begin expect process roots, preserved conditional action, and simulated outputs `ok1`-`ok5`; nearby legacy VPI `issue3901_vpi_expect_2017`/`2023`, `issue4548_vpi_repeat_2017`/`2023` and JSON `issue3901_vpi_expect_2017`/`2023`, `issue4205_vpi_process_stmt_roots_2017`/`2023` pass; Fast Linux green on `0bcb29971` |

## Skipped

## Fixes
- Fixes #4549
