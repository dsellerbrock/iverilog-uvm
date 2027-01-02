`timescale 1ns/1ns
// IEEE 1800-2017/2023 16.9.3-16.9.4, 16.13, 39.5.1-39.5.2: a scoped
// assertion reset invalidates history for explicitly clocked sampled-value
// calls owned by that assertion.  An untouched instance of the same named
// property and a standalone procedural consumer keep their samples.  The
// explicit sampler clock is preserved and coincident edges see the strictly
// prior sample.
module issue4025_reset_explicit_clock_sub(input bit sample_clk,
					  input bit eval_clk);
  integer errors = 0;
  logic [3:0] x = 4'd9;
  logic [3:0] exp = 4'd5;
  bit armed = 0;

  property p;
    @(posedge eval_clk) !armed ||
      ($past(x, 1, , @(posedge sample_clk)) == exp);
  endproperty

  a_ex: assert property (p)
    else begin
      errors++;
      $display("FAIL t=%0t exp=%0d", $time, exp);
    end
endmodule

module issue4025_reset_explicit_clock;
  bit sample_clk = 0, eval_clk = 0;
  integer errors = 0;

  initial begin
    sample_clk = 0;
    #10 sample_clk = 1;	// source edge t=10
    #15 sample_clk = 0;	// t=25
    #5  sample_clk = 1;	// source edge t=30
    #5  sample_clk = 0;	// t=35
    #5  sample_clk = 1;	// source edge t=40 (coincident)
    #10 sample_clk = 0;	// t=50
    #10 sample_clk = 1;	// t=60
    #10 sample_clk = 0;
  end

  initial begin
    eval_clk = 0;
    #20 eval_clk = 1;	// eval t=20
    #3  eval_clk = 0;	// t=23 reset
    #5  eval_clk = 1;	// eval t=28
    #4  eval_clk = 0;	// t=32
    #3  eval_clk = 1;	// eval t=35
    #3  eval_clk = 0;	// t=38
    #2  eval_clk = 1;	// eval t=40 (coincident)
    #2  eval_clk = 0;	// t=42
    #3  eval_clk = 1;	// eval t=45
    #3  eval_clk = 0;	// t=48
  end

  logic [3:0] px = 4'd11;
  logic [3:0] proc = 4'd0;
  always @(posedge eval_clk)
    proc = $past(px, 1, , @(posedge sample_clk));

  issue4025_reset_explicit_clock_sub sub(sample_clk, eval_clk);
  issue4025_reset_explicit_clock_sub sib(sample_clk, eval_clk);

  initial begin
    #1 sub.x = 4'd5; sib.x = 4'd5; px = 4'd6;
    #14 sub.x = 4'd6; sib.x = 4'd6; px = 4'd8;	// t=15
    #8  $rst_sub;				// t=23
    #2  sub.exp = 4'd9; sib.exp = 4'd5;		// t=25
        sub.armed = 1; sib.armed = 1;
    #4;						// t=29 (eval 28)
    #2  sub.exp = 4'd6; sib.exp = 4'd6;		// t=31
    #5;						// t=36 (eval 35)
    #1  sub.x = 4'd7; sib.x = 4'd7; px = 4'd10;	// t=37
    #2  sub.exp = 4'd6; sib.exp = 4'd6;		// t=39
    #2;						// t=41 (coincident eval 40)
    #2  sub.exp = 4'd7; sib.exp = 4'd7;		// t=43
    #3;						// t=46 (eval 45)

    if (errors + sub.errors + sib.errors == 0)
      $display("PASSED");
    else
      $display("FAILED errors=%0d",
	       errors + sub.errors + sib.errors);
    $finish;
  end

  initial begin
    #29 if (proc !== 4'd6) begin errors++; $display("FAIL_PROC t=%0t val=%0d", $time, proc); end
    #7 if (proc !== 4'd8) begin errors++; $display("FAIL_PROC t=%0t val=%0d", $time, proc); end
    #5 if (proc !== 4'd8) begin errors++; $display("FAIL_PROC t=%0t val=%0d", $time, proc); end
    #5 if (proc !== 4'd10) begin errors++; $display("FAIL_PROC t=%0t val=%0d", $time, proc); end
  end
endmodule
