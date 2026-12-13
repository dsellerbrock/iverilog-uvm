# #4514 — signed integral map key prints unsigned (parked)

## Reproducer

```systemverilog
module t;
  int fa[2][int];
  struct { int im[int]; } st;
  int am[string][int];
  initial begin
    fa[0][-1] = 7;
    st.im[-1] = 11;
    am["k"][-1] = 9;
    $display("fa=%p", fa);
    $display("st=%p", st);
    $display("am=%p", am);
  end
endmodule
```

Actual on batch head: keys print `4294967295`. A module-scope `int g[int]`
and a class property `int im[int]` print `-1` correctly.

## What is already known

- `dcbcb6634` made these shapes render at all (nested map, struct member,
  fixed-array element). Before it they printed `null` / `<container>`.
- `vvp/vpi_cobject.cc` formats an integral key with the signedness the
  layout records. Nothing else is needed in the runtime.
- `tgt-vvp/vvp_priv.h:emit_container_layout_suffix_` writes
  `<width><s|u><kind>[<s|u>]` after an `A` layer only when
  `assoc_property_value_kind_` returns a kind.
- That helper returns 0 when `integral_assoc_index_type_` returns 0, i.e.
  when `ivl_type_assoc_index(type)` is null.

## Exact blocker

For a struct member map, a fixed-array map element, and a nested map
element, the `ivl_type_t` that the target sees has no associative index
type (`ivl_type_assoc_index` is null), so no index width or signedness is
written into the layout record. `$typename(st.im)` still prints
`int$[int]`, so the index type exists in the frontend; it is dropped on
the way to the target for these shapes. A relaxed emit gate (emit digits
whenever the index type is integral, not only for class properties) was
tried and changed nothing for these shapes, which confirms the missing
index type rather than the gate.

## Tried and rejected

- Relaxing the `class_property || emitted` gate in
  `emit_container_layout_suffix_`: no change, index type absent.
- Emitting `I<width><s|u>` from `tgt-vvp/draw_class.c:show_queue_type_`
  for every integral-keyed map: no change, same reason.

## Next step

Find where the `ivl_type_t` handed to the target for an unpacked-struct
property, a fixed-array container element and a nested container element
loses its `netqueue_t::assoc_index_type_`. `elab_type.cc:
elaborate_assoc_array_type` does thread the index type, so the loss is in
the property/element type copy or in the target-facing accessor, e.g.
`t-dll-api.cc:ivl_type_assoc_index` reaching a type that is not the
elaborated `netqueue_t`. Then the existing digits path carries the
signedness and no runtime change is needed.

## Tests to run after the fix

`ivtest/regress-sv.list` and `ivtest/regress-vvp.list` rows for the
`%p`/assoc/map/struct neighbourhood, plus a new regression that prints
`-1` keys in all three shapes above.
