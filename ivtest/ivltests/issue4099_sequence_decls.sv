// IEEE 1800-2017 37.12/37.51, 1800-2023 37.12/37.53: sequence
// declarations are scope-owned VPI objects.
package p;
  sequence sq;
    1'b1;
  endsequence
endpackage

module top;
  sequence s;
    1'b1;
  endsequence

  sequence f(int x);
    x;
  endsequence

  for (genvar i = 0; i < 2; i++) begin : g
    sequence sg;
      1'b0;
    endsequence
  end

  initial begin
    #1 $seqdecl_check;
  end
endmodule
