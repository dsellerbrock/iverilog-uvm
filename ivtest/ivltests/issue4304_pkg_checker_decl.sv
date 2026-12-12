// A package-qualified checker instance must use the declaration selected
// by the package scope, not a same-named checker visible at the instance
// site (IEEE 1800-2017/2023 17.3). A package may also re-export the
// checker it imported, and the instance through that package must reach
// the original declaration.

package p;
  checker c(input logic a, event clk);
    cover property (@clk a) $display("p::c a=%0d at %0t", a, $time);
  endchecker
endpackage

// q imports the checker from p and re-exports it.
package q;
  import p::*;
  export p::*;
endpackage

module issue4304_pkg_checker_decl;
  logic clk = 0;
  logic sig = 1;

  always #5 clk = ~clk;

  // Local shadow: a checker with the same name but a different port name.
  // `p::c` must never select this declaration.
  checker c(input logic other, event clk);
    cover property (@clk other) $display("local c other=%0d at %0t", other, $time);
  endchecker

  p::c direct(.a(sig), .clk(clk));
  q::c via_q(.a(sig), .clk(clk));

  initial begin
    #1 $display("instances built");
    #11 $display("done");
    $finish(0);
  end
endmodule
