# Parked: issue #3493

Force RHS with a function call is evaluated only once instead of re-evaluating on operand changes.

Repro: see issue. `force target = b + f(c);` prints 4/4/4 instead of 4/6/10.

Root cause: `force_link_rhs_is_signal_()` in tgt-vvp/vvp_process.c returns 0 (not linkable) for a function-call RHS, so tgt-vvp emits the "sorry: procedural continuous assignments are not yet fully supported" warning and evaluates the RHS once at execution. #3649 fixed the add/subtract-constant case by allowing synthesis in elaborate.cc (`force_rhs_is_structural_`), but a function call cannot be synthesized into a structural net without inlining the function body, which ivl does not currently do for force RHS.

Blocker: generalizing force RHS to function calls requires either (a) inlining/synthesizing the function call into a net in elaborate.cc, or (b) a VVP runtime mechanism to re-evaluate an arbitrary RHS expression on operand change. Both are beyond the scope of a single VVP-only fix.

Issue: https://github.com/dsellerbrock/iverilog-uvm/issues/3493
