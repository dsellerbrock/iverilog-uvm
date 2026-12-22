// IEEE 1800-2017/2023 16.8, 37.51/37.53: sequence formal defaults that
// name a declared sequence or named event resolve in the declaring scope.
module inst;
  event tick;
  sequence inner; 1'b1; endsequence
  sequence wrap(sequence z = inner); z; endsequence
  sequence evseq(event t = tick); 1'b1; endsequence
  logic clk = 0;
  assert property (@(posedge clk) wrap());
endmodule

module top;
  inst u1();
  inst u2();
  sequence inner; 1'b0; endsequence
  event tick;
  initial begin
    #1 $check_named_defaults();
    #1 $finish;
  end
endmodule
