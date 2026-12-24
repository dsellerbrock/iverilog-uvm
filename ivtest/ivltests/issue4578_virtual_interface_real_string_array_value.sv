// IEEE 1800-2017/2023 21.2.1.6/21.2.1.7: %p on a fixed unpacked array of
// real or string through a virtual interface renders every declared element
// in declared order, in both dimensions, and $monitor shows the whole array.
module issue4578_virtual_interface_real_string_array_value;
  interface I;
    real r[2];
    real r2[2][2];
    real rd[1:0];
    string s[2];
    string s2[2][2];
    string sd[1:0];
  endinterface
  virtual I v;
  I u();

  initial begin
    u.r = '{1.5, 2.5};
    u.r2 = '{'{1.0, 2.0}, '{3.0, 4.0}};
    u.rd = '{5.5, 6.5};
    u.s = '{"ab", "cd"};
    u.s2 = '{'{"a", "b"}, '{"c", "d"}};
    u.sd = '{"ef", "gh"};
    v = u;
    $display("direct r=%p r2=%p rd=%p s=%p s2=%p sd=%p",
             u.r, u.r2, u.rd, u.s, u.s2, u.sd);
    $display("vif r=%p r2=%p rd=%p s=%p s2=%p sd=%p",
             v.r, v.r2, v.rd, v.s, v.s2, v.sd);
    $display("elem r0=%p r1=%p s0=%p s1=%p",
             v.r[0], v.r[1], v.s[0], v.s[1]);
    $monitor("mon r=%p s=%p", v.r, v.s);
    #1;
  end
endmodule
