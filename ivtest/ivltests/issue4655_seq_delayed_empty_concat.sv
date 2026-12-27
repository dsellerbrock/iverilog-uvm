module issue4655_seq_delayed_empty_concat;
  bit clk, a, b, c, d;
  int hit = 0;
  cover property (@(posedge clk) a ##2 (b[*0] or c) ##1 d) hit++;
  initial begin
    a = 1;
    #1 clk = 1;
    #1 clk = 0;
    a = 0;
    #1 clk = 1;
    #1 clk = 0;
    d = 1;
    #1 clk = 1;
    #1 clk = 0;
    d = 0;
    repeat (3) begin #1 clk = 1; #1 clk = 0; end
    $display("hit=%0d", hit);
    if (hit == 1) $display("PASSED"); else $fatal(1, "FAIL");
    $finish(0);
  end
endmodule
