# Batch 7: Freebuff compiler fixes

Progress: **11 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #4600 | d731fb2f3 | Remove hidden class-property member callbacks on monitor cancel | verified |
| 2 | #4604 | 96ba9d835 | Format and monitor enum, aggregate and virtual-interface array values | verified |
| 3 | #4601 | 417cc167d | Handle nested virtual-interface writes, monitors and dynamic members | verified |
| 4 | #4603 | b4de6e322 | Compare monitor values and reject object-stack expressions | verified |
| 5 | #4602 | a9997a5fe | Compare class monitor values and notify VPI property writes | verified |
| 6 | #4605 | 8704c4842 | Skip old-container deep copy on container property assignment | verified |
| 7 | #4606 | b2aae0f0a | Guard cyclic class formatting in %p recursion | verified |
| 8 | #4607 | 933130e58 | Expose non-static fixed class arrays and indexed paths through VPI | verified |
| 9 | #4608 | f4e46a969 | Operate on live virtual-interface containers | verified |
| 10 | #4609 | 6a154f38c | Restore vif member monitor callbacks and reject unpacked display values | verified |
| 11 | #4610 | f6f340f73 | Keep queue and associative containers when storing null into an element | verified |

## Tested scope

- New paired 2017/2023 regression `issue4600_virtual_interface_monitor_cancel` passed locally and on Fast Linux run `51683908226` for `d731fb2f3`; it checks `$monitor` replacement does not keep a virtual-interface member callback alive and `$fmonitor`/`$fclose` file output has no extra line after a later member write.
- New paired 2017/2023 regression `issue4604_display_monitor_types` failed before the fix (wrong `$display` output for enum/packed struct/union/packed array, dead `$monitor` for enum/time/struct net/packed array, `%p` null for virtual-interface array elements) and passed after locally in both modes and on Fast Linux run `51689207901` for `96ba9d835`; it also checks same-instance monitor suppression and class virtual-interface member formatting.
- New paired 2017/2023 regression `issue4601_virtual_interface_nested_modport` failed before the fix (dynamic-array/queue reads returned defaults, `$monitor(v.st.a)` did not reprint, and `$sscanf`/`$value$plusargs` wrote nested struct and struct-inside-struct fields through an input-only modport plus allowed/plain interfaces) and passed after locally in both modes and on Fast Linux run `51693033853` job `159795874191` for `417cc167d`.
- Focused local runs of `issue4565`, `issue4566`, `issue4567`, `issue4570`, `issue4571`, `issue4572`, `issue4573`, `issue4574`, `issue4575`, `issue4576`, `issue4577`, `issue4578`, `issue4600`, `issue4604`, and `issue4601` virtual-interface display/monitor/nested-property regressions passed 34/34 in the JSON runner in both 2017 and 2023 on the fixed build. The legacy focused run passed the new paired `issue4601` tests and all neighbors except the two pre-existing `issue4604` $finish path mismatches (`./ivltests/...` vs `ivltests/...`) untouched by this change.
- New paired 2017/2023 regressions `issue4603_monitor_stability`, `issue4603_class_handle_expression`, and `issue4603_net_array_percent_p` cover the four #4603 fixes. Pre-fix probes reproduced false `$monitor` reprints for same-value queue, dynamic-array, class-handle/null and fixed real/string/class array writes, the vvp `vthread_s::peek_object` assertion abort for a class-handle ternary in `$strobe`, and net-array `%p` index order for 1-D and 2-D arrays. The new tests passed after the fix locally in both editions (JSON 20/20 and 32/32 focused suites; legacy new tests 6/6, with only the two pre-existing #4604 path-prefix mismatches in the wider legacy neighbor run) and on Fast Linux run `51696502901` job `159807343321` for `b4de6e322`. The tests pin handle-identity monitor behavior (`c.x = 7` does not reprint `%p` of `c`), SORRY rejection for class-handle expressions, and declared-order `%p` for plain and multidimensional net arrays. `ci/check-def-exports.py` was not needed because `ivl_target.h` did not change.
- New paired 2017/2023 regressions `issue4602_monitor_xz`, `issue4602_nested_alias`, `issue4602_vpi_write`, `issue4602_automatic`, `issue4602_automatic_vif`, `issue4602_wide_index`, `issue4602_whole_array_display`, and `issue4602_queue_packed` cover the seven confirmed #4602 items and both suspected items. Pre-fix probes reproduced missed X/Z-only `$monitor` changes, missed nested alias and `$sscanf` writes, accepted automatic class/virtual-interface property handles, 32-bit truncation of a 64-bit dynamic-array index, whole fixed-array `%h` assertion/segfault including `$displayh`, the `&CPV`/`&APV` packed-typespec load errors for queue-of-packed-struct elements, stale `-0.0` reprints, and the `&APV` local queue load error. The new tests passed after the fix locally in both editions: JSON 16/16 new and 60/60 focused neighbors; legacy 16/16 new and 58/60 focused neighbors with only the two pre-existing `issue4604` path-prefix mismatches (`./ivltests/...` vs `ivltests/...`) untouched by this change. Also passed on Fast Linux run `51702893817` job `159828300601` for `a9997a5fe`. `ci/check-def-exports.py` was not needed because `ivl_target.h` did not change.
- Follow-up repair `b981482e2` fixed the real `issue4604` legacy gold-path bug by adding `issue4604_display_monitor_types_legacy.gold` with the `./ivltests/...` `$finish` prefix used by the legacy runner; the JSON runner keeps the `ivltests/...` gold. Both focused JSON and legacy runs passed 2/2, and the wider legacy nearby run now passes 38/38 with no path-prefix failures.
- New paired 2017/2023 `issue4605_queue_property_copy` regression covers #4605 with a calibrated CPU-time ratio of whole-queue property assignment against direct queue assignment (100,000 elements, 200 assignments per loop, three rounds). The rebuilt pre-fix vvp failed both JSON entries (`BENCH prop=0.741 local=0.925 ratio=0.802`, missing `BENCH PASS`); the fixed vvp passed both (`ratio=0.259` to `0.340`, limit `0.60`). Nearby JSON `issue4574`–`issue4576`, `issue4596`, `issue4559`, and `issue4600`–`issue4605` regressions passed 40/40; nearby legacy regressions passed 38/38. Also passed on Fast Linux run `51707385883` job `159843015960` for `8704c4842`. `ci/check-def-exports.py` was not needed because `ivl_target.h` did not change.

- New paired 2017/2023 regressions `issue4606_cyclic_class_percent_p` cover cyclic class-handle `%p` formatting. The pre-fix `vvp` hung inside `format_p_value()` and was killed by a 3-second timeout with exit 137 and no output; the fixed build prints `self='{v:1, next:...}`, the two-node cycle, shared non-cyclic sibling handles, `$sformatf("%p", ...)`, and bounded array-of-self output. Both variants passed locally in the JSON focused suite (32/32) and legacy focused suite (30/30), and passed on Fast Linux run `51711908281` job `159857814986` for `b2aae0f0a`. `ci/check-def-exports.py` was not needed because `ivl_target.h` did not change.
- New paired 2017/2023 `issue4607_class_vpi_array_handles` regression covers #4607. Before the fix, `top.c.a` was exposed as scalar `vpiIntVar` type 612 with size 32 (slot 0 only), `vpi_handle_by_index` returned null, and `top.c.a[1]`/`top.c.q[1]` name lookups returned null; the rebuilt pre-fix JSON run failed both modes on all four output markers. After the fix, the test checks fixed-array class properties as `vpiArrayVar` with declared `[4:5]` range, word handles by index and indexed name (`top.c.a[4]`, `top.c.a[5]`), reads/writes of integer, real, string and nested-object fixed-array properties, queue and dynamic-array indexed names, out-of-range rejection, and rejection of positional associative-array lookup. Local focused JSON passed 42/42 and VPI legacy passed 32/32; Fast Linux run `51714916735` job `159867533402` passed for `933130e58`. `ci/check-def-exports.py` was not needed because `ivl_target.h` did not change.
- New paired 2017/2023 regression `issue4608_virtual_interface_containers` covers #4608. Before the fix, the issue reproducer printed `A 6 0`, `B 2`, `C 0 null`, `D 0 0` and emitted `get_word`/`set_word` and null-queue warnings; the expanded test aborted at the `vthread.cc` `of_SET_DAR_OBJ_OBJ` `darray` assertion. After the fix, procedural dynamic-array/queue/associative-array operations work through a virtual interface for int, real, string, class-handle and packed-struct elements, including `delete`, `pop_front`, `pop_back`, `insert`, `foreach`, whole-container copies in both directions, and a virtual interface held in a class (`c.v.q.push_back(1)`). Local focused JSON `issue460*` passed 36/36, legacy focused SV passed 32/32, and nearby VPI legacy passed 32/32; Fast Linux run `51719221892` job `159881588161` passed for `f4e46a969`. `ci/check-def-exports.py` was not needed because `ivl_target.h` did not change.

- New paired 2017/2023 regression `issue4609_monitor_display_vif` covers #4609. Before the fix, the JSON run failed both modes: whole virtual-interface array `%p` printed `'{null, null}`, unformatted unpacked struct/union `$display` printed values with no warning instead of the warning and `<?>`, `$monitor` of a class-held virtual-interface real member and of dynamic/queue/string/real members missed later changes, and queue-of-virtual-interface `%p` monitor missed swaps between distinct instances. After the fix, all four confirmed items and the suspected queue `%p` item pass in both editions, including `$monitor(c.v.r)`, dynamic-array/queue/associative-array element monitors, unpacked struct/union warning plus `<?>`, whole fixed/dynamic/queue virtual-interface array `%p` rendering as `'<object>`, and identity-aware `%p` monitoring of a queue-of-virtual-interface element. Local focused JSON `issue460*` passed 38/38, legacy focused SV passed 34/34, and nearby VPI legacy passed 32/32; Fast Linux run `51723789729` job `159896483864` passed for `6a154f38c`. Also strengthened `issue4604_display_monitor_types` so enum, time, packed struct net and packed array each change in separate time steps, and extended `issue4600_virtual_interface_monitor_cancel` with real, string and array members. `ci/check-def-exports.py` was not needed because `ivl_target.h` did not change.

- New issue #4610 and paired 2017/2023 regression `issue4610_null_element_assignment` cover storing `null` into one element of a queue or associative array of handles. Before the fix, the pre-fix compiler generated `%store/obj` for the whole container and the regression printed `VQ 0 1 0`, `AA 0 1 0`, `CQ 0 1 0` with missing-entry warnings; after the fix it prints `VQ 2 1 22`, `AA 2 1 32`, `CQ 2 1 32`, keeps `WH 0` for whole-container null assignment, and prints `PASSED`. The root cause was the `IVL_EX_NULL` whole-container branch in `tgt-vvp/stmt_assign.c:show_stmt_assign_sig_queue` taking precedence over `ivl_lval_idx(lval)`; it now applies only when there is no indexed or nested l-value. Local nearby JSON passed 60/60 and legacy SV passed 76/76; Fast Linux run `51727000192` job `159906883936` passed for `f6f340f73`. `ci/check-def-exports.py` was not needed because `ivl_target.h` did not change.

## Skipped

None yet.

## Fixes

Fixes #4600
Fixes #4604
Fixes #4601
Fixes #4603
Fixes #4602
Fixes #4605
Fixes #4606
Fixes #4607
Fixes #4608
Fixes #4609
Fixes #4610
