class item #(int H = 32); int h; endclass
class base #(type T = int); T req; endclass
class mid #(int H = 32) extends base #(item#(H)); endclass
class drv #(int H = 32) extends mid #(H);
  function void put(item#(H) i); req = i; endfunction
endclass
module t; drv #(32) d = new; item #(32) i = new;
  initial begin i.h = 5; d.put(i); $display("ok %0d", d.req.h); $display("PASSED"); end
endmodule
