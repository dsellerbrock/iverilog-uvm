// IEEE 1800-2017/2023 21.2.3: $monitor re-displays its whole argument list
// when a fixed-array class property argument changes an element.
module issue4564_fixed_array_property_monitor;
  class C;
    int arr[2];
    function new(); arr = '{1, 2}; endfunction
  endclass
  C c;

  initial begin
    c = new();
    $monitor("a=%p", c.arr);
    #1 c.arr[0] = 5;
    #1 c.arr[0] = 5;   // same value, no change
    #1 c.arr[1] = 6;
  end
endmodule
