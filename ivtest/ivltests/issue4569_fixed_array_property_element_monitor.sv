// IEEE 1800-2017/2023 25.9 and 21.2.3: a constant element of a fixed-array
// class property is a valid $monitor argument and re-displays only when that
// monitored element changes.
class issue4569_class;
  int a[2];
endclass

module issue4569_fixed_array_property_element_monitor;
  issue4569_class c;

  initial begin
    c = new();
    c.a[0] = 1;
    c.a[1] = 2;
    $monitor("a0=%0d", c.a[0]);
    #1 c.a[0] = 3;
    #1 c.a[0] = 3;   // same value, no change
    #1 c.a[1] = 4;   // other element, no change
    #1 c.a[0] = 5;
  end
endmodule
