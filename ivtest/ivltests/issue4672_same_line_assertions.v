module k (output logic err); assign err = 0; endmodule
module t;
  struct packed {logic req;} s = 1;
  logic clk = 0, rst_ni = 1;
  k u_c ();
  a1: assert property (@(posedge clk) $stable(rst_ni) |-> !u_c.err); if (1) begin : h a2: assert property (@(posedge clk) s.req); end
  initial #1 begin $display("ok"); $display("PASSED"); end
endmodule
