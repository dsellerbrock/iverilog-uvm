// IEEE 1800-2017/2023 7.6: an unpacked net-array port connection can place
// the array declaration before the drivers of its word nets. Type metadata
// must defer its width check until those words attach during link cleanup
// (issue #4490).
module child(input logic [7:0] input_words [2]);
  initial #5 $display("PASSED");
endmodule

module top;
  logic [7:0] source_0, source_1;
  logic [7:0] input_words [2];
  assign input_words[0] = source_0;
  assign input_words[1] = source_1;
  child dut(.input_words(input_words));

  initial begin
    source_0 = 8'h12;
    source_1 = 8'h34;
    #1;
    if (input_words[0] !== 8'h12 || input_words[1] !== 8'h34)
      $fatal(1, "bad values");
  end
endmodule
