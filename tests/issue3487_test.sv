// IEEE 1800-2023 28.8 / 4.9.5: tran between nets of a user-defined net
// type resolves the connected nets as if they were a single net, so the
// resolution function sees the drivers of both nets (issue #3487).
module issue3487_test;
  function automatic logic [7:0] fs(input logic [7:0] drivers[]);
    logic [7:0] r = 0;
    foreach (drivers[i]) r += drivers[i];
    return r;
  endfunction
  function automatic logic or1(input logic drivers[]);
    logic r = 0;
    foreach (drivers[i]) r |= drivers[i];
    return r;
  endfunction

  nettype logic [7:0] ns with fs;
  nettype logic        os with or1;

  ns a, b;
  assign a = 8'd1;
  assign b = 8'd10;
  tran (a, b);

  os s, t;
  assign s = 1'b1;
  assign t = 1'b0;
  tran (s, t);

  int errors = 0;
  initial #1 begin
    if (a !== 8'd11 || b !== 8'd11) begin
      $display("FAIL vector: a=%b b=%b (expected 11 11)", a, b);
      errors += 1;
    end
    if (s !== 1'b1 || t !== 1'b1) begin
      $display("FAIL scalar: s=%b t=%b (expected 1 1)", s, t);
      errors += 1;
    end
    if (errors == 0)
      $display("PASS");
    else
      $display("%0d failures", errors);
    $finish;
  end
endmodule
