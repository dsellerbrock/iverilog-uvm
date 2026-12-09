/* IEEE 1800-2017/2023 10.9: the bare '{} pattern is a memberless pattern.
   Under -gcommercial-unsafe it is a warning, and it keeps its historical
   meaning of an empty container. */
module top;
  typedef int map_t[string];
  map_t m;

  initial begin
    m["k"] = 7;
    m = '{};          // warning, historical empty container
    if (m.num() != 0) begin
      $display("FAILED: map not cleared, num=%0d", m.num());
      $finish;
    end
    $display("PASSED");
    $finish;
  end
endmodule
