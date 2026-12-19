# Parked: issue #3968

Blocker: the handoff branch `handoff/freebuff-issue-3968` contains a stale
`candidate.patch` that does not apply to current main. `git apply --check`
fails in `elab_expr.cc`, `elaborate.cc`, `pform.cc`, `tgt-vvp/eval_real.c`,
`tgt-vvp/eval_string.c`, `tgt-vvp/eval_vec4.c`, `tgt-vvp/vvp_process.c`,
`vvp/codes.h`, `ivtest/regress-sv.list`, and `ivtest/regress-vvp.list`.
The handoff README has no design notes or prerequisite list. The patch also
touches the postponed-region global-past history path broadly, so it cannot be
verified or applied as-is.

Next step: reproduce #3968 on current main, identify the missing postponed
history behavior, and write a fresh bounded patch with 2017/2023 regressions.
