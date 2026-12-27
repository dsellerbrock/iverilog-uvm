// IEEE 1800-2017/2023 16.9.4: $rising_gclk compares the LSB of the operand
// sampled at the evaluation tick with the LSB sampled at the first strictly
// later global clock tick.
module issue4327_rising_gclk;
  timeunit 1ns;
  timeprecision 1ns;
  bit gclk = 0;
  bit a = 0;
  int cnt = 0;
  logic op = 1'b0;
  logic [0:7] av = 8'b0;

  always #5 gclk = ~gclk;
  always @(negedge gclk) cnt++;
  global clocking g @(posedge gclk); endclocking

  initial #12 a = 1;

  p_basic: assert property (@(posedge gclk) ($rising_gclk(a)) == (cnt == 0))
    $display("basic PASS %0t", $time);
  else
    $display("basic FAIL %0t", $time);

  p_op: assert property (@(posedge gclk) $rising_gclk(op))
    $display("op PASS %0t", $time);
  else
    $display("op FAIL %0t", $time);

  p_av: assert property (@(posedge gclk) $rising_gclk(av))
    $display("av PASS %0t", $time);
  else
    $display("av FAIL %0t", $time);

  // Exercise 0->1, 1->X, X->1, 1->0, 0->Z and Z->1 on a scalar operand.
  initial begin
    #6  op = 1'b1;
    #10 op = 1'bx;
    #10 op = 1'b1;
    #10 op = 1'b0;
    #10 op = 1'bz;
    #10 op = 1'b1;
    #10 op = 1'b0;
  end

  // Ascending packed range: only the rightmost (LSB) index counts.  A
  // transition of the MSB alone must not create a rising edge.
  initial begin
    #6  av = 8'b10000000;
    #10 av = 8'b10000001;
    #10 av = 8'b00000001;
    #10 av = 8'b00000000;
    #10 av = 8'b00000001;
  end

  initial #76 $finish;
endmodule
