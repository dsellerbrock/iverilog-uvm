module issue4655_seq_empty_concat;
  bit clk, a = 0, b = 0, c = 1;
  int empty_hit = 0;
  cover property (@(posedge clk) (a[*0] or b) ##0 c) empty_hit++;
  initial begin
    repeat (3) begin #1 clk = 1; #1 clk = 0; end
    $display("hit=%0d", empty_hit);
    if (empty_hit == 0) $display("PASSED"); else $fatal(1, "FAIL");
    $finish(0);
  end
endmodule
