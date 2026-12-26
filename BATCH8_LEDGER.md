# Batch 8: Freebuff compiler fixes

Progress: **12 of 50 verified**.

Merge rule: merge this batch only when it has 50 verified fixes and the full `test` workflow passes on the batch branch.

## Ledger

| # | Issue | Commit | Title | Status |
|---|-------|--------|-------|--------|
| 1 | #863 | 4cb8912b2 | Honor IEEE default assertion type in assertion control tasks | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue863_assertoff_unique_if` cover `$assertoff` suppression and `$asserton` restoration of unique-if/unique-case violation reports plus `$assertkill`; baseline emitted the unique-if warning during `$assertoff`; updated `issue2873_violation_control` gold outputs to the IEEE 255 default assertion mask; focused legacy 14/14 and JSON 16/16 pass including assert-control neighbors; `ivl_target.h` unchanged; Fast Linux run `51925614745` job `160542796489` green on fix commit |

| 2 | #3688 | 40c465aaa | Wake parked @(event.triggered) waiters on the next trigger | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue3688_event_triggered_always` cover `always @(e.triggered)` and an automatic event loop re-arming inside a trigger slot, and the existing expiration regression now checks that end-of-slot expiration does not wake the parked waiter while the next t=3 trigger does; baseline exposed `transitions=1` and automatic `changes=1`; after the fix focused legacy 22/22 and JSON 10/10 pass including named-event/#3826 neighbors; `ivl_target.h` unchanged; Fast Linux run `51928310535` job `160551330738` green on fix commit |

| 3 | #4083 | cd097d64e | Sample nested named block events and emit end samples on normal loop jumps | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue4083_nested_block_events` cover exact `outer.inner` hierarchical selection among same-named nested blocks, distinct begin/end values, repeated entry with at_least=2, self-disable and second-process disable suppression, break/continue leaving monitored blocks, and a mixed task/nested-block event list; baseline failed `@@(begin outer.inner ...)` as a class-method target and rejected break/continue blocks with unsupported block-event sampling; after the fix focused legacy 10/10 and JSON 10/10 pass including #3620/#4082/#625/#4085 block-event neighbors; `ivl_target.h` unchanged; Fast Linux run `51934575121` job `160571100295` green on fix commit |

| 4 | #4084 | cdf7c2d29 | Sample named fork block events and suppress cancelled ends | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue4084_fork_block_events` cover normal `fork : b ... join` with two delayed branches and exact begin/end values and ticks, `join_any` parent exit versus detached branch completion, `join_none` immediate parent exit versus detached branch completion, external `disable b` suppression, and branch self-disable suppression; baseline sampled at spawn with end coverage 0.0; after the fix focused legacy 14/14 and JSON 14/14 pass including #3620/#4082/#4083/#4085/#625 block-event neighbors; `ivl_target.h` changed for the completion guard accessor and `ci/check-def-exports.py` passes with the `ivl.def` export; Fast Linux run `51939514720` job `160586614813` green on fix commit |

| 5 | #4086 | d4c6a11f1 | Sample embedded covergroup block events on the owning object | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue4086_embedded_block_events` cover two objects where only the called object's bins advance, guarded `iff (en == 1)` expression coverpoint sampling, a method invocation with no constructed group, normal task flow/return versus explicit `disable` end-sample suppression, inherited and overridden virtual method calls through a base handle, and a static target sampling all constructed groups; baseline failed with six unsupported block-event compile errors; after the fix focused legacy 16/16 and JSON 16/16 pass including #3620/#4082/#4083/#4084/#4085/#625 neighbors; `ivl_target.h` unchanged; Fast Linux run `51945175701` job `160604395987` green on fix commit |

| 6 | #4087 | 5bd7c3464 | Bind receiver-qualified class method block events | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue4087_receiver_block_events` cover two instances with aliased selector handles, selected alias versus unselected object, coalesced `or` aliases evaluating one sample, null selector with no match, reassigning the selector between calls, virtual override dispatch through a base handle, explicit `disable` end-sample suppression, embedded receiver properties filtered by owner object and alias mask with an independent disabled task, and receiverless binding for a static target; baseline failed with unsupported receiver-qualified block-event compile errors; after the fix focused legacy 18/18 and JSON 18/18 pass including #3620/#4082/#4083/#4084/#4085/#4086/#625 neighbors; `ivl_target.h` unchanged; Fast Linux run `51954095801` job `160632377239` green on fix commit |
| 7 | #3005 | 22952ddf1 | Validate eventually ranges and lower unbounded s_eventually | verified; new paired -g2017/-g2023 JSON regressions `issue3005_property_range` and `issue3005_property_range_fail` keep legal `always [2:$]`, `always [2:3]`, `eventually [1:2]`, and `s_eventually [0:$]` code compiling and running, reject invalid `eventually [2:$]`, `eventually [-1:2]`, `eventually [3:2]`, and `eventually [$:2]` ranges with exact diagnostics, and lower `s_eventually [0:$]` to the unbounded strong form; baseline accepted all four invalid eventually forms; focused JSON 4/4 and nearby legacy 3/3 pass; `ivl_target.h` unchanged; Fast Linux run `51958905918` job `160647429552` green on fix commit |

| 8 | #3815 | 5439f9ec3 | Dispatch Boolean until verdicts per attempt | verified; new paired -g2017/-g2023 legacy, JSON, and VPI regressions `issue3815_until_first` and `issue3815_until_cohort` cover first-tick verdicts for all four until forms, per-attempt Reactive dispatch with original start times, multi-attempt cohorts, sampled wide four-state operands, disable/assertoff/assertkill/finish behavior, and VPI callbacks; baseline rejected the legal pass action with `sorry` and failed first-tick until handling; after the fix focused legacy 4/4 and JSON 4/4 pass, and nearby until-continuation legacy 16/16 and JSON 16/16 pass; `ivl_target.h` unchanged; Fast Linux run `51963610535` job `160662245724` green on fix commit |

| 9 | #3793 | c77630b24 | Evaluate goto and nonconsecutive nexttime repetitions | verified; new paired -g2017/-g2023 legacy, JSON, and VPI callback regressions `issue3793_nexttime_control`, `issue3793_nexttime_finish`, and `issue3793_nexttime_repetition` cover nexttime with goto and nonconsecutive repetition operands, pass/fail actions, strong and weak end-of-simulation failures, disable and assertion control, and per-attempt verdict start times through VPI callbacks; baseline failed all three new sources with `sorry: 'nexttime' is supported only with a boolean operand`; after the fix focused legacy 10/10 and JSON 12/12 pass including named-Boolean and nexttime-actions neighbors, and the updated `issue2672_sva_repetition_boolean_operand` CE tests pass legacy 2/2 and JSON 2/2; `ivl_target.h` unchanged; Fast Linux run `51968009049` job `160676177739` green on fix commit |

| 10 | #4050 | e725aaf9f | Resolve live checker always_ff leaves after binding actuals | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue4050_checker_event_actual_bindings` cover singleton and forwarded checker event formals with live/sampled compound actuals `{rst,d}` and `{d,rst}`, a compound actual mixing a live event operand with sampled data, and an `or` event-list case checking `11` then `00`; the original `ev=posedge rst` reproduction prints `q1=10 q2=01` and `PASS` on both editions; baseline gave `q1=00 q2=00`; after the fix focused legacy 6/6 and JSON 8/8 pass including #3387, #4049, and #3142 checker event neighbors; `ivl_target.h` unchanged; Fast Linux run `51973994389` job `160695088042` green on fix commit |

| 11 | #4048 | 746c861a2 | Expose multidimensional module arrays and ranges through VPI | verified; new paired -g2017/-g2023 legacy VPI and JSON regressions `issue4048_vpi_multidim_instance_array` cover `inst[3:2][-1:1]` ranges in order, direct leftmost bounds, size six, all six element names/handles and array back-links, mixed-index and full-name lookups including rejected inner/outer/partial tuples, a packed connection list, and a portless control; baseline failed both legacy VPI and JSON editions because multidimensional arrays were skipped; after the fix focused legacy VPI 2/2 and JSON 6/6 pass including #1261 and #1264 instance-array neighbors; `ivl_target.h` changed for rank/range/count accessors and `ci/check-def-exports.py` passes (838 exports match); Bison conflict signature 17 shift/reduce, 6 reduce/reduce; Fast Linux run `51980307337` job `160715003783` green on fix commit |

| 12 | #3816 | 3e07bf853 | Resolve bounded Boolean eventually on first match | verified; new paired -g2017/-g2023 legacy and JSON regressions `issue3816_bounded_boolean_eventually` cover the `s_eventually[0:0]` pass arm, `[1:3]` first true on the third tick with two aged starts passing together and no duplicate on a later true sample, parameter-resolved bounds, last-tick hit, fully elapsed miss, X/Z and wide nonzero Boolean conversion, clock ending before the upper bound for weak vacuous pass and strong fail, and kill/disable finish suppression; baseline rejected the legal pass action with `sorry`; after the fix focused legacy 12/12 plus 5/5 nearby liveness/eventually and JSON 11/11 pass including #3005, #3815, and #3793 neighbors; `ivl_target.h` unchanged; Fast Linux run `51985045137` job `160730072573` green on fix commit |

## Skipped

None yet.

## Fixes

Fixes #863
Fixes #3688
Fixes #4083
Fixes #4084
Fixes #4086
Fixes #4087
Fixes #3005
Fixes #3815
Fixes #3793
Fixes #4050
Fixes #4048
Fixes #3816

