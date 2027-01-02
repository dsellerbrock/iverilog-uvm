`define INNER(a, b, c) \
  if (a > b) { \
    a < c; \
  }
`define DIST(a, b = 2) \
  `INNER(a, b, \
         (1 << 4) - 1)
`define CHECK(w) $display("%s", `"w`");
module t;
  initial begin
    `CHECK(`DIST(v))
    $display("ok");
    $display("PASSED");
  end
endmodule
