// IEEE 1800-2017/2023 21.2.3: $monitor re-displays its whole argument list
// when a class handle argument changes to another object or null.
module issue4560_class_monitor;
  class C;
    int x;
    function new(int v); x = v; endfunction
  endclass
  C c, c2;

  initial begin
    c = new(1);
    c2 = new(9);
    $monitor("c=%p", c);
    #1 c = c2;
    #1 c = c2;   // same handle, no value change
    #1 c = null;
  end
endmodule
