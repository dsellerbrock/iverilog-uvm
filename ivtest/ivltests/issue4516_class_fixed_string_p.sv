// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p of a fixed string array
// class property read as an expression keeps every slot, in declared order.
class cfg_c;
  string s[2];
  string t[1:2];
  string one;
endclass

module issue4516_class_fixed_string_p;
  cfg_c c;

  initial begin
    c = new;
    c.s[0] = "a";
    c.s[1] = "b";
    c.t[1] = "left";
    c.t[2] = "right";
    c.one = "solo";
    $display("expr %p", c.s);
    $display("part %p", c.t);
    $display("one %p", c.one);
    $display("handle %p", c);
    $display("elem %p %p", c.s[0], c.t[2]);
  end
endmodule
