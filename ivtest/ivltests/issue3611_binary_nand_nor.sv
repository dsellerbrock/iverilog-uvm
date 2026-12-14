// The binary ~& and ~| forms are an Icarus Verilog extension, not
// SystemVerilog operators (IEEE 1800-2017/2023 A.8.6, 11.4.8). They are
// accepted only with -gcommercial-unsafe; this test checks their values.

module issue3611_binary_nand_nor;
  logic [1:0] a, b;
  logic [1:0] nand_v, nor_v;

  initial begin
    a = 2'b01;
    b = 2'b10;
    nand_v = a ~& b;
    nor_v = a ~| b;
    $display("nand=%b nor=%b", nand_v, nor_v);
    $finish(0);
  end
endmodule
