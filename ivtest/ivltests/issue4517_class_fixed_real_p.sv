// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p of a fixed real array
// class property read as an expression keeps every slot, in declared order.
class cfg_c;
  real r[2];
  real t[1:2];
  real one;
endclass

module issue4517_class_fixed_real_p;
  cfg_c c;

  initial begin
    c = new;
    c.r[0] = 1.5;
    c.r[1] = 2.5;
    c.t[1] = 3.25;
    c.t[2] = 4.75;
    c.one = 9.0;
    $display("expr %p", c.r);
    $display("part %p", c.t);
    $display("one %p", c.one);
    $display("handle %p", c);
    $display("elem %p %p", c.r[0], c.t[2]);
  end
endmodule