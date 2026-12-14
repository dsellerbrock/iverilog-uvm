// The binary NAND and NOR operators are not SystemVerilog operators
// (IEEE 1800-2017/2023 A.8.6, 11.4.8); strict modes must reject them.

module issue3611_binary_nand_nor_bad;
  logic a, b;
  logic x, y;

  initial begin
    a = 1;
    b = 0;
    x = a ~& b;
    y = a ~| b;
    $display("x=%0b y=%0b", x, y);
  end
endmodule
