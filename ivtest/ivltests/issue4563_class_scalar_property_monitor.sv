// IEEE 1800-2017/2023 21.2.3: $monitor re-displays its whole argument list
// when a real or string class property argument changes, but not on
// unrelated or unchanged writes.
module issue4563_class_scalar_property_monitor;
  class C;
    real r;
    string s;
    int y;
    function new(); r = 1.5; s = "aa"; y = 0; endfunction
  endclass
  C c;

  initial begin
    c = new();
    $monitor("r=%0.1f s=%s", c.r, c.s);
    #1 c.r = 2.5;
    #1 c.y = 9;      // unrelated property, no change to r or s
    #1 c.r = 2.5;    // same value, no change
    #1 c.s = "bb";
  end
endmodule
