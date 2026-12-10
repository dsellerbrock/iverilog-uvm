# Issue #4426 reproduction (blocked: needs new compiler/runtime metadata)

Base: origin/main 38674597a.

## Fixture

```systemverilog
interface vif_t; logic a; endinterface
class C;
  virtual vif_t vif;       // nonstatic scalar
  static virtual vif_t svif;
  int x;
  virtual vif_t arr[2:3];  // fixed array with nonzero bounds
  function new(); endfunction
endclass
module top;
  C c;
  vif_t i();
  initial begin
    c = new;
    c.vif = i;
    #1 $probe4426;
    #1 $finish;
  end
endmodule
```

The VPI probe acquires the concrete typespec with
`vpi_handle(vpiClassTypespec, vpi_handle_by_name("top.c", 0))` and iterates
`vpiVariables` and `vpiVirtualInterfaceVar`.

## Observed on origin/main 38674597a (both -g2017 and -g2023)

```
typespec-from-var type=630 str=630
  var[1] type=728 name=svif full=svif
  vpiVariables count=1
  vif[1] type=728 name=svif
  vpiVirtualInterfaceVar count=1
```

Only the static member appears. The nonstatic scalar `vif`, the fixed
array `arr`, and the ordinary property `x` are absent. `vpiScopeClass`
falls through to `module_iter`, which scans `__vpiScope::intern`; nonstatic
class properties live only in the class layout that
`tgt-vvp/draw_class.c:draw_class_in_scope` emits.

## Missing capability

- No compiler-emitted declaration metadata (source declaration ownership,
  resolved virtual-interface or modport type) is bound to the concrete
  class typespec before object construction.
- No dedicated `vpiVirtualInterfaceVar` selector exists on
  `vpiScopeClass`; it cannot use `class_type` runtime links because those
  are attached only when an object exists.
- Fixed-array property bounds and specialization-dependent types are not
  available to a scope-owned declaration handle.

A correct fix therefore needs new layout metadata and scope-owned
declaration handles, not a small iterator change. No partial patch was
opened.
