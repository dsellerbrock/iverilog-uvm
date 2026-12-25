// IEEE 1800-2017/2023 21.2.1.1: a fixed unpacked net array of 8-bit elements
// is legal as an unformatted $display/$write argument and prints its bytes.
module issue4623_net_byte_array_display;
  wire [7:0] wa[2];
  wire [7:0] wd[2:1];

  assign wa[0] = "A";
  assign wa[1] = "B";
  assign wd[2] = "C";
  assign wd[1] = "D";

  initial begin
    $display(wa);
    $display("N=%s", wa);
    $write(wa, "|", wd, "\n");
    $display(wd);
    $display("D=%s", wd);
    $display("%p", wa);
  end
endmodule
