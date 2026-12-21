module issue4204_vpi_process_declarations;
  logic clk = 0;
  logic a = 0, b = 0, c = 0, d = 0, latched = 0;

  always #5 clk = ~clk;
  always @(posedge clk) a <= ~a;
  always (* keep = "true" *) @(negedge clk) b <= a;
  always_comb c = a & b;
  always_ff @(posedge clk) d <= c;
  always_latch if (clk) latched = c;
  always assert property (@(posedge clk) 1'b1);

  initial begin : short_initial
    #0;
  end

  initial begin : main
    $issue4204_scan;
    #1;
    $issue4204_scan;
    $finish;
  end

  final begin
    $display("FINAL_RAN");
  end
endmodule
