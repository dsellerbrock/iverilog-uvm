// IEEE 1800 §40.2.1: the #3543 statement-coverage reducer requires automatic
// instrumentation from a Chapter 40 call with only plain edition flags.
module dut;
  logic clk = 0; always #5 clk = ~clk;
  logic bit_signal = 0;
  always #7 bit_signal = ~bit_signal;
  logic [1:0] st = 0;
  always @(posedge clk) case (st) 2'd0: st <= 2'd1; 2'd1: st <= 2'd2; 2'd2: st <= 2'd3; default: st <= 2'd0; endcase
  assert property (@(posedge clk) 1);
endmodule
module top;
  dut u();
  int r, m, g;
  initial begin
    #100;
    r = $coverage_control(`SV_COV_CHECK, `SV_COV_STATEMENT, `SV_COV_HIER, $root);
    m = $coverage_get_max(`SV_COV_STATEMENT, `SV_COV_HIER, $root);
    g = $coverage_get(`SV_COV_STATEMENT, `SV_COV_HIER, $root);
    if (r !== `SV_COV_OK)
      $fatal(1, "statement check=%0d expected=%0d", r, `SV_COV_OK);
    if (m <= 0)
      $fatal(1, "statement max=%0d expected > 0", m);
    if (g <= 0 || g > m)
      $fatal(1, "statement get=%0d max=%0d expected 0 < get <= max", g, m);
    $display("statement check=%0d max=%0d get=%0d", r, m, g);
    $display("PASSED");
    $finish;
  end
endmodule
