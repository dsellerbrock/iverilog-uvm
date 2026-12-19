# Parked: issue #3956

Blocker: the handoff branch `handoff/freebuff-issue-3956` contains only a
`docs/conformance/BLOCKERS.md` note, not a compiler patch. The issue requires
next-tick deferred evaluation for `$future_gclk` and related functions, which
depends on the shared recorded-tick input from #3954/#3955. Those prerequisites
are not merged on current main, and the existing NFA/composite engines have no
next-tick deferral hook. A bounded local fix would fabricate verdicts or shift
the whole property evaluation by one tick.

Next step when unblocked: merge #3954/#3955, then reuse their recorded-tick
input in `pform_make_temporal_assertion_` and
`pform_make_composite_assertion_`, relax the parser gate for property/sequence
expressions, and add 2017/2023 reducers in both runners.
