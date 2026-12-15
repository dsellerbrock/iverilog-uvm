# Parked: issue #4522 (shortreal range constraint)

Split from #3540. Plain scalar rand shortreal now elaborates (fixed in #3540,
commit 231562bc2). A range constraint fails at solve time:
  ERROR: constraint model width 32 does not match property width.

Root cause: vvp/vvp_z3.cc treats shortreal as a 32-bit bitvector property.
`real_scalar` in elaborate.cc is only true for type_real, so shortreal emits
"p:IDX:32" (no :r suffix). Even if :r were emitted, scalar_real_property_ref_
requires width==64 and get_prop_var marks the var real at 64-bit width.

Fix needs a binary32 real path:
- elaborate.cc: emit ":r" (or new suffix) for shortreal, width 32.
- vvp/vvp_z3.cc: parse_prop/parse_elem/parse_member/... accept 32-bit real
  leaves; scalar_real_property_ref_ (or a shortreal variant) uses get_real and
  mark_real with 32-bit width; get_prop_var supports 32-bit real vars.
- mark_real/real_constants handling for binary32 (NaN/inf/subnormal).
- vvp thread receive/store paths already convert via #4105's helper.

Blocker: touches IR emission, solver parsing, real-var construction, and
real_constants lookup across many parse_* functions. Multi-day, not a single
VVP-only fix. Tracked as #4522.

Issue: https://github.com/dsellerbrock/iverilog-uvm/issues/4522
