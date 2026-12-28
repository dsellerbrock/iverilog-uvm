# Batch 9: Freebuff compiler fixes

Progress: **6 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4660 | c287c5a15 | Start `@sequence` attempts before the wait begins | verified; removed the wait-time `active` gate so the lowered sequence assertion runs from time zero and the private endpoint event wakes processes already waiting; updated `sv_sva_sequence_event` to expect the late wait at 35 and added paired `-g2017`/`-g2023` legacy and JSON regressions `issue4660_sequence_event_wait` covering two late waiters and a repeated wait; baseline printed `late 45` and `again 65`; focused legacy 14/14 and JSON 16/16 pass including sequence-event neighbors `issue4379`, `issue4380`, `issue708`, and `sv_sva_sequence_event`; `ivl_target.h` unchanged; Fast Linux run `52203056404` job `161429091105` green on fix head `ed8a7e3f2` |
| 2 | #4658 | df314411a | Apply delays to whole unpacked net array assignments | verified; propagated rise/fall/turn-off delays and sampled-delay handling to each generated array-element driver and used whole-value delay for multi-bit elements, matching scalar/vector continuous assignments; added paired `-g2017`/`-g2023` legacy and JSON regressions `issue4658_unpacked_array_delay` checking the array against an equivalent vector assignment; baseline failed at time 4 with `array 1 2 vector x`, fixed run prints `PASS`; focused legacy 11/11 and JSON 13/13 pass including `issue1514_nettype_array_delay`, `issue3498_array_delay`, `sv_net_decl_delay_vector`, `issue4354_computed_contassign_delay`, `issue3814_always_actions`, and `issue1309_delay_device`; `ivl_target.h` unchanged; Fast Linux run `52230783306` job `161517884400` green on fix head `df314411a` |
| 3 | #4659 | 5affd4963 | Preserve modport concat selects and delayed property NBAs | verified; applied packed selects to the selected leaves of concatenated modport-expression l-values and emitted atomic nonblocking property stores for concatenated virtual-interface outputs with a shared constant delay and one RHS snapshot; added paired `-g2017`/`-g2023` legacy and JSON regressions `issue4659_modport_concat_select_nba` covering whole, part-high, part-low, bit select, delayed NBA, and zero-delay NBA; baseline printed `part 0 9` and rejected the delayed NBA, fixed run prints `PASS`; focused legacy 16/16 and JSON 24/24 pass including modport concat, read-modify-write, scope, virtual-interface NBA, and rejection tests; `ivl_target.h` unchanged; Fast Linux run `52234154217` job `161528508416` green on fix head `5affd4963` |

| 4 | #3550 | 166cb44c4 | Diagnose illegal uses of global clocking future functions | verified; added specific IEEE 1800 16.9.4 diagnostics for $future_gclk nested calls, use in assertions with sequence match items, procedural use outside property/sequence expressions, and use in assertion action blocks, replacing generic sorry messages; updated `issue3953_bad` gold and added paired `-g2017`/`-g2023` legacy and JSON regressions `issue3550_gclk_future_context` and `issue3550_gclk_future_elaboration` covering all five restrictions; baseline emitted generic sorry or accepted the illegal action-block use; focused legacy 6/6 and JSON 18/18 pass including `issue3953`, `issue3953_bad`, `issue3958_future_postponed`, `issue3964_no_global`, `issue4327_rising_gclk`, `issue4328_falling_basic`, `issue3549`, and the new tests; `ivl_target.h` unchanged; Fast Linux run `52239132044` job `161544328095` green on fix head `166cb44c4` |
| 5 | #4239 | 9dc9e6b6c | Freeze dynamic clocking selectors for all wait kinds | verified; extended the procedural event-expression freeze path to unqualified waits and multi-bit indexed part-selects of clocking inputs, allowed selector function calls, and added a lazy frozen-slot branch opcode so a selector function runs once per arm instead of on every recipe replay; added paired `-g2017`/`-g2023` legacy and JSON regressions `issue4239_clocking_dynamic_select` covering unqualified dynamic bit and indexed part-select waits, Table 9-2 posedge/negedge LSB rules, selector function call count, staggered static-task calls, automatic re-entry, unknown selector stability, and partially out-of-range slices; baseline failed the new regression and the fixed run passed; focused legacy 6/6 and JSON 6/6 pass including `issue3065_clocking_dynamic_index` and `issue3065_event_control_dynamic_index` for both editions; `ivl_target.h` unchanged; Fast Linux run `52248175715` job `161573011374` green on fix head `9dc9e6b6c` |
| 6 | #3929 | 53aecda40 | Read real state dynamic-array and queue elements in constraints | verified; admitted state reads of existing binary64 elements in class real dynamic arrays and queues for `-g2023`, carried the real element type through `delem` and dynamic foreach templates, resolved state-selected subscripts with signed/out-of-range absent handling and X/Z diagnostics, and rejected active real element references; added legacy and JSON regressions `issue3929_real_state_containers_2023` and `issue3929_integral_state_control_{2017,2023}` covering constant subscripts, state-selected subscripts, foreach ranges, legal fractional values, changed-value failure, and guarded absent indices for real queues/dynamic arrays plus integral controls; baseline probes warned "not representable in the constraint solver" and `randomize(null)` returned 0, and fixed runs pass; focused legacy 7/7 and JSON 7/7 pass including existing rand-real tests, and nearby legacy 8/8 and JSON 8/8 pass including fixed-real and state-selected fixed-array tests; `ivl_target.h` unchanged; Fast Linux run `52254528220` job `161593373433` green on fix head `53aecda40` |

## Skipped

None yet.

## Fixes

Fixes #4660
Fixes #4658
Fixes #4659
Fixes #3550
Fixes #4239
Fixes #3929
