// IEEE 1800-2017/2023 21.2.3: $monitor of a whole fixed real/string array
// property re-displays after any element changes, for class properties and
// virtual-interface properties.
module issue4583_fixed_real_string_property_monitor;
  interface I;
    real r[2];
    string s[2];
  endinterface
  class C;
    real r[2];
    string s[2];
  endclass
  virtual I v;
  I u();
  C c;

  initial begin
    u.r = '{1.5, 2.5};
    u.s = '{"ab", "cd"};
    v = u;
    c = new;
    c.r = '{3.5, 4.5};
    c.s = '{"ef", "gh"};
    $display("disp vif r=%p s=%p c r=%p s=%p", v.r, v.s, c.r, c.s);
    $monitor("t=%0t vif r=%p s=%p c r=%p s=%p",
             $time, v.r, v.s, c.r, c.s);
    #1 v.r[1] = 6.5;
    #1 v.s[1] = "ij";
    #1 c.r[1] = 7.5;
    #1 c.s[1] = "kl";
    #1 u.r[1] = 9.5;
    #1;
  end
endmodule
