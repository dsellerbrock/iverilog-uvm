// IEEE 1800-2017/2023 11.4.12.2: when one concatenation operand is a
// string expression, every other operand is implicitly converted to string,
// including integral operands.
module sv_typed_string_concat_mixed_fail;
  localparam string PREFIX = "prefix";
  localparam string BAD = {PREFIX, 8'h41};
  initial $display("%s", BAD);
endmodule
