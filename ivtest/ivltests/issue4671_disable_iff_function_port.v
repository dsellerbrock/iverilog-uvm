module leaf (input logic rst_ni); endmodule
module r (input logic clk, rst_ni, m, q);
  function automatic logic f(logic v); return v; endfunction
  leaf u_leaf (.rst_ni);
  a1: assert property (@(posedge clk) disable iff (!rst_ni || f(m)) q |-> q);
endmodule
module t;
  logic clk = 0, rst_ni = 1, m = 0, q = 1;
  r u_r (.*);
  initial begin #1 clk = 1; #1 $display("ok"); $display("PASSED"); end
endmodule
