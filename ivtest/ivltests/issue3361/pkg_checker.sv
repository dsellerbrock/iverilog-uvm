package p1;
  checker c(logic a);
  endchecker
endpackage

package p2;
  checker c(logic a);
  endchecker
endpackage

module top;
  import p1::*;
  logic a = 1'b1;
  p1::c u1(a);
  p2::c u2(a);
  c u3(a);
  initial begin
    #1;
    $display("PASSED");
    $finish;
  end
endmodule
