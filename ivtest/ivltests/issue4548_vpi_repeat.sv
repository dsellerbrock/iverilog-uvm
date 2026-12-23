// IEEE 1800-2017/2023 37.62/37.64: VPI repeat controls carry live fixed-array
// words and indexed part-selects, keep explicit casts, and omit counts that
// have no VPI handle without evaluating a count system function twice.
module top;
  bit clk = 0;
  logic [3:0] words [0:3];
  logic [7:0] v_part, v_sys;
  int i = 1;
  logic q1, q2, q3, q4, q5, q6, q7;

  task cases;
    begin
      q1 <= repeat (words[i]) @(posedge clk) 1'b1;
      q2 = repeat (words[i]) @(posedge clk) 1'b1;
      q3 <= repeat (v_part[i +: 2]) @(posedge clk) 1'b1;
      q4 = repeat (v_part[i +: 2]) @(posedge clk) 1'b1;
      q5 <= repeat (int'(words[i])) @(posedge clk) 1'b1;
      q6 <= repeat (v_sys[$issue4548_index()]) @(posedge clk) 1'b1;
      q7 = repeat (1) @(posedge clk) 1'b1;
    end
  endtask

  initial begin
    words[1] = 4'd2;
    v_part = 8'b0000_0100;
    v_sys = 8'b0000_0010;
    $issue4548_probe;
    $issue4548_finish;
  end
endmodule
