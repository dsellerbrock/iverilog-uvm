class item #(int H = 32);
  bit [H-1:0] h;
endclass
class base #(type T = int);
  T req;
endclass
class drv #(int H = 32) extends base #(item#(H));
  function void put(item#(H) i); req = i; endfunction
endclass
module t;
  drv #(32) d = new;
  item #(32) i = new;
  initial begin
    i.h = 5;
    d.put(i);
    $display("%0d", d.req.h);
    $display("PASSED");
  end
endmodule
