// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p of a class handle keeps
// every slot of a fixed array of associative arrays, in declared order. An
// empty leading slot, a later slot with data, a one-dimensional map sibling
// and a true null handle are covered.
class cfg_c;
  int m[string];
  int fixed[2][string];
endclass

module issue3890_class_fixed_assoc_p;
  cfg_c c;
  cfg_c nil;

  initial begin
    c = new;
    c.m["a"] = 1;
    c.fixed[1]["y"] = 3;
    $display("c=%p", c);
    $display("fixed=%p", c.fixed);
    $display("null=%p", nil);
  end
endmodule
