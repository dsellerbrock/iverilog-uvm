// Issue #3966: global past-history startup seeding and two-state edge
// predicates (IEEE 1800-2017/2023 16.5.1, 16.9.3-16.9.4).
module sva_past_seed_edge;

   logic clk = 0;
   logic [3:0] xreg;             // uninitialized four-state operand
   logic [3:0] dreg = 4'h5;      // declaration value, overwritten at t0
   logic r;                      // X -> 1 before the first edge
   logic [1:0] z = 2'b0z;       // Z -> 0 before the first edge
   logic [3:0] u = 4'b0000;     // upper-bit-only change
   int tick = 0;
   int errors = 0;

   global clocking gc @(posedge clk); endclocking
   always #5 clk = ~clk;
   always @(posedge clk) tick++;

   initial begin
      dreg = 4'hA;
      r = 1'b1;
      z = 2'b00;
   end

   initial begin
      @(negedge clk);
      u = 4'b0010;
   end

   // On the first sampled edge, $past sees the default sampled values
   // established after declaration initialization and before initial writes.
   ap_past_x_first: assert property (@(posedge clk)
      (tick == 0) |-> ($past_gclk(xreg) === 4'bxxxx))
      else begin $display("FAIL past_x_first"); errors++; end
   ap_past_expr_first: assert property (@(posedge clk)
      (tick == 0) |-> ($past_gclk(dreg + 4'd1) === 4'h6))
      else begin $display("FAIL past_expr_first"); errors++; end
   ap_past_d_first: assert property (@(posedge clk)
      (tick == 0) |-> ($past_gclk(dreg) === 4'h5))
      else begin $display("FAIL past_d_first"); errors++; end
   ap_stable_x_first: assert property (@(posedge clk)
      (tick == 0) |-> ($stable_gclk(xreg) === 1'b1))
      else begin $display("FAIL stable_x_first"); errors++; end
   ap_rose_x1: assert property (@(posedge clk)
      (tick == 0) |-> ($rose_gclk(r) === 1'b1))
      else begin $display("FAIL rose_x1"); errors++; end
   ap_fell_z0: assert property (@(posedge clk)
      (tick == 0) |-> ($fell_gclk(z) === 1'b1))
      else begin $display("FAIL fell_z0"); errors++; end
   ap_rose_x_x: assert property (@(posedge clk)
      (tick == 0) |-> ($rose_gclk(xreg) === 1'b0))
      else begin $display("FAIL rose_x_x"); errors++; end
   ap_fell_x_x: assert property (@(posedge clk)
      (tick == 0) |-> ($fell_gclk(xreg) === 1'b0))
      else begin $display("FAIL fell_x_x"); errors++; end

   // u changes only in an upper bit after the first edge. Edge predicates
   // inspect the LSB; stable/changed and $past inspect the whole value.
   ap_rose_upper_change: assert property (@(posedge clk)
      (tick == 1) |-> ($rose_gclk(u) === 1'b0))
      else begin $display("FAIL rose_upper_change"); errors++; end
   ap_fell_upper_change: assert property (@(posedge clk)
      (tick == 1) |-> ($fell_gclk(u) === 1'b0))
      else begin $display("FAIL fell_upper_change"); errors++; end
   ap_stable_upper_change: assert property (@(posedge clk)
      (tick == 1) |-> ($stable_gclk(u) === 1'b0))
      else begin $display("FAIL stable_upper_change"); errors++; end
   ap_changed_upper_change: assert property (@(posedge clk)
      (tick == 1) |-> ($changed_gclk(u) === 1'b1))
      else begin $display("FAIL changed_upper_change"); errors++; end
   ap_past_upper_change: assert property (@(posedge clk)
      (tick == 1) |-> ($past_gclk(u) === 4'b0000))
      else begin $display("FAIL past_upper_change"); errors++; end

   initial begin
      repeat (3) @(negedge clk);
      if (errors == 0) begin
         $display("PASS: past seed and two-state edge predicates");
         $display("PASSED");
      end else begin
         $display("FAIL: %0d assertion failure(s)", errors);
         $fatal(1);
      end
      $finish;
   end

endmodule
