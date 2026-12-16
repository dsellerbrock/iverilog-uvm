`include "defs.svh"
`include "other.svh"
module top;
  initial begin
    if (`VAL + `OTHER != 42) $fatal(1, "bad include value");
    $display("PASSED");
  end
endmodule
