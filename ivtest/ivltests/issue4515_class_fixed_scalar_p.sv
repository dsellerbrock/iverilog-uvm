// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p of a class handle keeps
// every slot of a fixed real, integral or string property, in declared order.
class cfg_c;
  real r[2];
  int i[2];
  string s[2];
endclass

module issue4515_class_fixed_scalar_p;
  cfg_c c;
  string fmt;

  initial begin
    c = new;
    c.r[0] = 1.5;
    c.r[1] = 2.5;
    c.i[0] = 1;
    c.i[1] = 2;
    c.s[0] = "a";
    c.s[1] = "b";
    $display("c=%p", c);
    fmt = $sformatf("%p", c);
    $display("fmt=%s", fmt);
    $display("data=%0d %.1f %s", c.i[1], c.r[1], c.s[1]);
  end
endmodule
