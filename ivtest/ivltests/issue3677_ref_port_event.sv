module child(ref int x);
  initial begin
    #1 $display("child-read %0d", x);
    x = 9;
    #1 x <= 12;
  end
  initial begin @(x); $display("child-event %0d", x); end
endmodule
module top;
  int a = 4;
  child c(a);
  initial begin
    #3 $display("parent %0d", a);
    a = 15;
    #1 $display("final %0d", a);
  end
endmodule
