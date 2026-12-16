# Batch 3: Freebuff compiler fixes

Progress: **3 of 50 verified**.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #3903 | `f06ddfa1a` | Expose source cycle delays and their bounds in expect properties | verified; legacy VPI + JSON tests (`-g2017`/`-g2023`), standalone test, and nearby #3904 tests pass |
| 2 | #4354 | `83850bdbe` | Evaluate computed continuous-assignment delays at RHS changes | verified; new #4354 regression plus nearby legacy vvp/VPI and JSON delay tests (`-g2017`/`-g2023`) pass; Fast Linux run `49773777312` green |
| 3 | #4373 | `2027e9bec` / `19ba0e4ba` | Preserve every fixed dimension in associative map values | verified; new #4373 regression plus nearby #4372 legacy VPI and JSON tests (`-g2017`/`-g2023`) pass; Fast Linux run `49790983850` green |

## Skipped

None.

Fixes #3903
Fixes #4354
Fixes #4373
