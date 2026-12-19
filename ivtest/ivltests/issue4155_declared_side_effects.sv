package issue4155_helpers;
  let positive(x) = x > 0;
endpackage

class issue4155_class;
  rand int value;
  constraint c1 { $signed(++value) > 0; }
  constraint c2 { $signed((value += 1)) > 0; }
  constraint c3 { if (1'b0) (value = 5) > 0; }
  constraint c4 { value dist { 0 := (value += 1) }; }
  constraint c5 { issue4155_helpers::positive((value -= 1)); }
  constraint c6 { $signed(
      value
        ++
  ) > 0; }
endclass

module issue4155_declared_side_effects;
  initial begin
    issue4155_class item;
    item = new;
    if (!item.randomize()) $display("unexpected");
  end
endmodule
