module issue4205_vpi_process_stmt_roots;
  logic clk = 1'b0;
  logic a = 1'b0;
  logic b = 1'b0;
  logic comb = 1'b0;
  logic ff = 1'b0;
  int auto_marker = 0;

  // always #5 -> vpiDelayControl root.
  always #5 clk = ~clk;

  // Explicit event control root, with a clocked update.
  always_ff @(posedge clk) ff <= a & b;

  // Singleton source begin under always_comb -> vpiBegin with one child.
  always_comb begin comb = a & b; end

  // Short initial that completes before the later scans.
  initial begin
    $issue4205_scan;
    #1;
  end

  // Empty source begin -> an empty vpiBegin root.
  initial begin end

  // Named source block with an automatic local and its frame prefix.
  initial begin : auto_initial
    automatic int saved = 7;
    auto_marker = saved;
  end

  // Main initial with observable combinational/clocked updates.
  initial begin
    #2;
    $issue4205_scan;
    a = 1'b1;
    b = 1'b1;
    #4;
    $issue4205_scan;
    $finish;
  end
endmodule
