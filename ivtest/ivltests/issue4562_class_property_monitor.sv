// IEEE 1800-2017/2023 21.2.3: $monitor re-displays its whole argument list
// when a class property argument changes, but not on unrelated writes.
module issue4562_class_property_monitor;
  class C;
    int x;
    int y;
    function new(int a, int b); x = a; y = b; endfunction
  endclass
  C c, c2;

  initial begin
    c = new(1, 2);
    c2 = new(9, 8);
    $monitor("x=%0d", c.x);
    #1 c.x = 5;
    #1 c.y = 7;   // unrelated property, no change to c.x
    #1 c.x = 5;   // same value, no change
    #1 c = c2;
    #1 c = null;
  end
endmodule
