# Freebuff handoff: issue #3814

Existing issue: https://github.com/dsellerbrock/iverilog-uvm/issues/3814

Rework of PR #4214 (swarm/L1-3814, 2026-11-19), which can no longer be merged. It replaces the `op == 12` (always / s_always) block in pform.cc's pform_make_temporal_assertion_, but main has since rewritten that block differently: assertion-control attempt lifetimes (a finite always[m:n] attempt expires at age n after $assertoff; unbounded `always` stays live) and mark_sva_property_operand in pform_sva_unprop. Re-implement #3814 on current main (74ecc7ea or later), keeping main's assertion-control behaviour, and carry over #4214's tests (issue3814_always_actions / issue3814_always_zero, both editions). candidate.patch is #4214's diff for reference only: it does not apply to current main. Reference the new PR in a comment on #4214 so it can be closed.

Check current main and open PRs before starting. The local loop has handed this issue off; verify any candidate and run the required tests.
