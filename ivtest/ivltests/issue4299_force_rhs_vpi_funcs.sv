// Force RHS system-function calls share one VPI call site per source
// occurrence (IEEE 1800-2017/2023 36.8.2, 37.3.5, 38.15).
module top;
  logic [7:0] forced_add;
  logic [7:0] forced_pair;
  bit ok = 1;

  initial begin
    $issue4299_setup;
    force forced_add = $issue4299_fn(3) + 8'd4;
    force forced_pair = $issue4299_fn(1) + $issue4299_fn(2);
    #1;
    if (!$issue4299_check) ok = 0;
    if (forced_add !== 8'h27) begin
      $display("FAIL forced_add=%h expected 27", forced_add);
      ok = 0;
    end
    if (forced_pair !== 8'h43) begin
      $display("FAIL forced_pair=%h expected 43", forced_pair);
      ok = 0;
    end
    if (ok) $display("PASS issue4299 force RHS VPI function calls");
    else $display("FAIL issue4299 force RHS VPI function calls");
  end
endmodule
