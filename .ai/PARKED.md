# Parked: issue #4287

Constant x index into a multi-dimensional packed array reads 0000000x
instead of xxxxxxxx. The constant path folds the x index to a width-1 x
and zero-extends, while the run-time path returns all x.

Root cause: ivl constant-expression folding for a packed-array bit select
with an X/Z index. The fold produces a one-bit x value and zero-extends it
to the element width, instead of propagating x to every bit of the element.

Blocker: the fix lives in ivl constant evaluation (const.cc / expr.cc),
and ivl cannot be rebuilt in this environment (no flex). Out of scope for
a VVP-only fix.

Issue: https://github.com/dsellerbrock/iverilog-uvm/issues/4287
