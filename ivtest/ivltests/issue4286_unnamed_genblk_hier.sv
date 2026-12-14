// Issue #4286: IEEE 1800-2017/2023 27.6 says an unnamed generate block
// has no name that can be used in a hierarchical name. The implicit
// genblk<n> name exists for external interfaces (VPI) only, so a source
// hierarchical reference through it must be rejected.

module top;
  if (1) begin
    logic [7:0] b = 8'h5a;
  end

  if (1) begin
    logic [7:0] c = 8'h3c;
  end

  initial $display("%h", top.genblk1.b);
  initial $display("%h", top.genblk2.c);
endmodule
