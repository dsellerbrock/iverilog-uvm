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
  item #(16) bad = new;
  initial d.put(bad);
endmodule
