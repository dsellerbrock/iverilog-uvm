// IEEE 1800-2017/2023 3.13: package variables do not make a module
// instance ambiguous because modules are in the definitions namespace.
package p1;
  int foo;
endpackage
package p2;
  int foo;
endpackage
module foo;
  initial begin
    $display("foo ran");
    $finish(0);
  end
endmodule
module top;
  import p1::*;
  import p2::*;
  foo u();
endmodule
