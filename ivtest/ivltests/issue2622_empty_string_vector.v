// IEEE 1800-2023 6.16 / 21.2.1.7: a string constant's leading NUL bytes are
// not printed, and an empty string prints nothing. This applies to plain
// Verilog string constants as well as SystemVerilog strings.
module tb;
  initial begin
    $display("[%s]", "");
    $display("[%s]", "\000a\000b");
  end
endmodule
