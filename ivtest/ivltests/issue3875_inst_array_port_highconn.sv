// Whole-broadcast actuals on one-dimensional module instance arrays keep
// the complete actual as vpiHighConn of every element's port.
// IEEE 1800-2023 23.3.3.5 and 37.14 detail 3 (issue #3875).
module issue3875_child(input logic p);
endmodule

module issue3875_inst_array_port_highconn;
  logic a;
  logic b;

  issue3875_child ar[1:0](a);
  issue3875_child br[1:0](.p(b));
  issue3875_child cr[1:0]();

  initial begin
    a = 1'b1;
    b = 1'b0;
    #1;
    $issue3875_probe;
    $finish;
  end
endmodule
