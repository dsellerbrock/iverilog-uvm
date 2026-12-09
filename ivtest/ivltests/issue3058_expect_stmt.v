// Issue #3058: a procedural `expect' statement must be exposed through VPI
// as vpiExpectStmt (IEEE 1800-2017 37.73 / 2023 37.75), not as the plain
// vpiBegin of its lowered implementation block.
module top;

  logic clk = 0;
  logic a = 1;

  task automatic inspect_me;
    expect (@(posedge clk) a) $display("yes"); else $display("no");
    $display("after");
    begin
      $display("plain1");
      $display("plain2");
    end
  endtask

  initial begin
    $probe;
    $finish;
  end

endmodule
