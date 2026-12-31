// IEEE 1800-2017 37.73 / 1800-2023 37.75 (#3902, part 2 of #3058):
// a plain clocked Boolean expect exposes a vpiPropertySpec with its
// clocking-event graph and Boolean property expression.
module top;
  logic clk = 0, a = 1, b = 0, en = 1;
  task automatic plain;
    expect (@(posedge clk) a) begin end
  endtask
  task automatic compound;
    expect (@(posedge clk) a && b) begin end
  endtask
  task automatic neg_edge;
    expect (@(negedge clk) a) begin end
  endtask
  task automatic iff_guard;
    expect (@(posedge clk iff en) b) begin end
  endtask
  initial begin
    #1;
    $t3902_probe();
    $display("ISSUE3902 PASSED");
    $display("PASSED");
    $finish;
  end
endmodule
