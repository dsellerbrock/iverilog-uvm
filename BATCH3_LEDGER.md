# Batch 3: Freebuff compiler fixes

Progress: **19 of 50 verified**.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #3903 | `f06ddfa1a` | Expose source cycle delays and their bounds in expect properties | verified; legacy VPI + JSON tests (`-g2017`/`-g2023`), standalone test, and nearby #3904 tests pass |
| 2 | #4354 | `83850bdbe` | Evaluate computed continuous-assignment delays at RHS changes | verified; new #4354 regression plus nearby legacy vvp/VPI and JSON delay tests (`-g2017`/`-g2023`) pass; Fast Linux run `49773777312` green |
| 3 | #4373 | `2027e9bec` / `19ba0e4ba` | Preserve every fixed dimension in associative map values | verified; new #4373 regression plus nearby #4372 legacy VPI and JSON tests (`-g2017`/`-g2023`) pass; Fast Linux run `49790983850` green |
| 4 | #4374 | `604b0ce39` | Validate variable-size fixed-matrix map sources | verified; new #4374 positive and rejection regressions plus nearby #4372/#4373 legacy VPI and JSON tests (`-g2017`/`-g2023`) pass; Fast Linux run `49798143548` green |
| 5 | #4370 | `999609b01` | Stage checked map literals inside positional container assignments | verified; new #4370 class-property and module fixed/dynamic/queue map regression plus nearby #3909/#3910/#4372/#4373/#4374 legacy VPI and JSON tests (`-g2017`/`-g2023`) pass; Fast Linux run `49806053602` green |
| 6 | #4371 | `2e1f9cbc2` | Stage checked nested associative map patterns | verified; new #4371 whole class/signal and selected store2 nested associative map regression plus nearby #3909/#3910/#4370/#4372/#4373/#4374 legacy VPI and JSON tests (`-g2017`/`-g2023`) pass; Fast Linux run `49811843515` green |
| 7 | #4155 | `38f4b7fdf` | Reject declared constraint side effects before lowering | verified; new #4155 strict CE and unsafe runtime direct/nested regressions plus nearby #2952 and packed-member unsafe strict legacy VPI and JSON tests (`-g2017`/`-g2023`) pass; Fast Linux run `49821540181` green |
| 8 | #4156 | `554fd3d65` | Validate side effects in inline randomize constraints | verified; new #4156 strict CE and unsafe runtime ordinary/rooted/scope regressions plus nearby #2952, #4155, packed-member unsafe strict, and existing scope-failure legacy VPI and JSON tests (`-g2017`/`-g2023`) pass; Fast Linux run `49828585859` green |
| 9 | #4203 | `48b9bae41` | Support ##1 suffix after grouped multiclock antecedents | verified; new #4203 timed assert/cover and unsupported ##2 CE regressions plus nearby #4202, #3802, #1397, and single-group control legacy VPI and JSON tests (`-g2017`/`-g2023`) pass under both SVA engines; Fast Linux run `49840290227` green |
| 10 | #3656 | `3bdce8762` | Trim left-stream unpack `with` targets to actual width | verified; new #3656 constant and variable-range `with` unpack regressions plus nearby #3679 and `sv_stream_with_*` legacy VPI and JSON tests (`-g2017`/`-g2023`) pass; Fast Linux run `49851685301` green on fix commit |
| 11 | #3350 | `aebf2bc3f` | Accept zero clocking skews in IEEE 1800-2017 mode | verified; new #3350 zero-skew regression plus nearby #1414, #1535, #1536, and clocking skew legacy VPI and JSON tests (`-g2017`/`-g2023`) pass; Fast Linux run `49857999050` green on fix commit |
| 12 | #3401 | `cc80d814c` | Support -incdir in library map declarations | verified; new #3401 two-directory map include regression plus nearby #4114 and c33 library-map/configuration legacy VPI and JSON tests (`-g2017`/`-g2023`) pass; Fast Linux run `49863661393` green on fix commit |
| 13 | #3572 | `02e16eea1` | Return class typespec from class variable vpiTypespec | verified; new #3572 class-variable `vpiTypespec` regression plus nearby #1297, #3571, #2946, #2948, #3745, #4426 and #4427 VPI class/typespec JSON tests (`-g2017`/`-g2023`) pass; Fast Linux run `49869761202` green on fix commit |
| 14 | #3587 | `26f12ec52` | Expose sequence declaration formals through VPI | verified; new #3587 sequence-formal iterator regression plus nearby sequence/property VPI and legacy assertion tests pass (8/8 legacy, 10/10 JSON; `-g2017`/`-g2023`); `ci/check-def-exports.py` passes; Fast Linux run `49878087364` green on fix commit |
| 15 | #3570 | `ec12f17cd` / `5df814dae` | Expose value parameter vpiTypespec | verified; new #3570 value-parameter `vpiTypespec` regression plus nearby parameter and VPI typespec tests pass (6/6 legacy, 10/10 JSON; `-g2017`/`-g2023`); `ci/check-def-exports.py` passes; Fast Linux run `50129731435` green on fix commit |
| 16 | #3574 | `4e8c55b19` | Expose element typespec for packed arrays | verified; new #3574 packed-array `vpiElemTypespec` regression plus nearby VPI typespec tests pass (8/8 legacy VPI, 26/26 JSON; `-g2017`/`-g2023`); `ci/check-def-exports.py` passes; Fast Linux run `50136583413` green on fix commit |
| 17 | #3593 | `698f7a16a` | Support vpiAssertionLock and vpiAssertionUnlock | verified; new #3593 lock/unlock behavioral regression plus nearby assertion-control tests pass (16/16 JSON, 4/4 legacy VPI; `-g2017`/`-g2023`); `ci/check-def-exports.py` passes; Fast Linux run `50141208545` green on fix commit |
| 18 | #4102 | `83270a02d` | Expose declared typespecs on sequence formals | verified; new #4102 sequence-formal typespec regression plus nearby sequence/property/typedef tests pass (22/22 JSON, 10/10 legacy VPI; `-g2017`/`-g2023`); `ci/check-def-exports.py` passes; Fast Linux run `50148788692` green on fix commit |
| 19 | #4101 | `ba89367c5` | Report sequence formal directions | verified; new #4101 sequence-formal direction/identity regression plus nearby sequence/property/typedef tests pass (24/24 JSON, 12/12 legacy VPI; `-g2017`/`-g2023`); `ci/check-def-exports.py` passes; Fast Linux run `50153947345` green on fix commit |

## Skipped

None.

Fixes #3903
Fixes #4354
Fixes #4373
Fixes #4374
Fixes #4370
Fixes #4371
Fixes #4155
Fixes #4156
Fixes #4203
Fixes #3656
Fixes #3350
Fixes #3401
Fixes #3572
Fixes #3587
Fixes #3570
Fixes #3574
Fixes #3593
Fixes #4102
Fixes #4101
