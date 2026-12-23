// IEEE 1800-2023 39.3.2: vpiStartLine, vpiColumn, vpiEndLine and
// vpiEndColumn on a concurrent assertion identify its source range.
// Columns are 1-based; the range starts at the assertion label when
// present (or at the assert/assume/cover keyword otherwise) and ends at
// the last token of the assertion item.  vpiLineNo keeps the keyword line.
module top;
  logic clk = 1;
  logic x = 1;

  simple: assert property (@(posedge clk) x);

  spread: assert property (@(posedge clk)
                           x) else $error("spread failed");

  assumed: assume property (@(posedge clk) x);

  covered: cover property (@(posedge clk) x) $display("covered");

  offset:
    assert property (@(posedge clk) x);

  initial $check_source_range;
  initial #1 $finish;
endmodule
