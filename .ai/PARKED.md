# Parked: issue #3044

VPI exposes a wait statement as vpiBegin instead of vpiWait. The statement
node type is assigned during tgt-vvp code generation, not in vvp runtime,
so the fix is in the target backend (tgt-vvp) and possibly the statement
 lowering in ivl.

Blocker: requires ivl/tgt-vvp changes and rebuild; cannot verify locally.
Issue: https://github.com/dsellerbrock/iverilog-uvm/issues/3044
