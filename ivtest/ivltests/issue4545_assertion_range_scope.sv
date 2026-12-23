// IEEE 1800-2017/2023 39.3.2: nested assertions do not replace an outer
// assertion label, expect reports its complete range, and the column after
// a +=> path operator stays correct on the same line.
module top;
  logic clk = 1;
  logic x = 1;
  logic a = 0, z;
  specify (a +=> z) = (1, 1); endspecify outer3: assert property (@(posedge clk) x);
outer:
  assert property (@(posedge clk) x) else assert (x);
outer2:
  assert property (@(posedge clk) x) begin inner: assert (x); end
  initial begin
    expect (@(posedge clk) x)
      $display("ok");
    #2;
    $finish;
  end
  initial $check_issue4545;
  initial begin #1 clk = 0; #2 clk = 1; end
endmodule
