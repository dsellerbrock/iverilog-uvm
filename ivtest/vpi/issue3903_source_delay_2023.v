// IEEE 1800-2017 37.52 / 1800-2023 37.54 (#3903, part 3 of #3058):
// expect properties preserve their source cycle-delay operators and
// bounds; the C probe walks the preserved graph through vpiSourceGraph
// and checks op type, operands, bounds, and iterator length.
module top;
  logic clk = 0, a = 1, b = 0;
  int fixed_done = 0, rng_done = 0, lead_done = 0, unb_done = 0;
  always #5 clk = ~clk;
  initial begin @(posedge clk); #1 b = 1; end
  // fixed chain lowering
  initial expect (@(posedge clk) a ##2 b) fixed_done++;
  // automaton lowering, bounded window
  initial expect (@(posedge clk) a ##[1:3] b) rng_done++;
  // automaton lowering, leading (unary) delay
  initial expect (@(posedge clk) ##2 b) lead_done++;
  // automaton lowering, unbounded range
  initial expect (@(posedge clk) a ##[1:$] b) unb_done++;
  initial begin
    #1;
    $t3903_probe();
    #60;
    if (fixed_done == 1 && rng_done == 1 && lead_done == 1
	&& unb_done == 1) begin
      $display("ALL DONE");
      $display("PASSED");
    end else
      $display("INCOMPLETE %0d %0d %0d %0d",
	       fixed_done, rng_done, lead_done, unb_done);
    $finish;
  end
endmodule
