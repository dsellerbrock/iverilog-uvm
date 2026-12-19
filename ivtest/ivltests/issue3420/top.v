config c;
  design top;
  default liblist b;
endconfig

module top;
  wire o;
  reg i = 0;
  p u(o, i);
  initial begin
    #1;
    if (o === 1'b0)
      $display("PASSED");
    else
      $display("FAILED: %b", o);
  end
endmodule
