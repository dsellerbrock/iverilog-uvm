// IEEE 1800-2017/2023 21.2.1: displaying a whole fixed-array property with
// a numeric format that has no array rendering reports a diagnostic instead
// of aborting. Applies to direct, nested and virtual-interface access.
interface issue4602_arr_iface;
  int a[2];
endinterface

module issue4602_whole_array_display;
  class C; int a[2]; endclass
  class O; C in; endclass
  class H; virtual issue4602_arr_iface v; endclass
  issue4602_arr_iface i();
  C c = new;
  O o = new;
  H h = new;
  initial begin
    o.in = new;
    h.v = i;
    c.a[0] = 7;
    o.in.a[0] = 8;
    i.a[0] = 9;
    $display("%h", c.a);
    $displayh(c.a);
    $display("%h", o.in.a);
    $displayh(o.in.a);
    $display("%h", h.v.a);
    $displayh(h.v.a);
  end
endmodule
