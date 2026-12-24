// IEEE 1800-2017/2023 21.2.1.6: %p on a fixed unpacked array through a
// virtual interface keeps every declared element in both dimensions, and
// $monitor re-displays the whole array on element and whole-array writes.
module issue4577_virtual_interface_fixed_array_value;
  interface I;
    int a[2];
    int a2[2][3];
  endinterface
  virtual I v;
  I u();

  initial begin
    u.a = '{5, 6};
    u.a2 = '{'{1, 2, 3}, '{4, 5, 6}};
    v = u;
    $display("direct a=%p a2=%p", u.a, u.a2);
    $display("vif a=%p a2=%p", v.a, v.a2);
    $display("elem a0=%0d a1=%0d a2=%0d", v.a[0], v.a[1], v.a2[1][2]);
    $monitor("m a=%p", v.a);
    #1 v.a[1] = 8;
    #1 v.a = '{9, 10};
    #1;
  end
endmodule
