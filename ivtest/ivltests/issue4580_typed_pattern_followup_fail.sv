// IEEE 1800-2017/2023 7.4.3 / 10.9.1: a typed assignment-pattern operand
// of a fixed unpacked-array comparison must have the same shape and element
// type as the array.
module issue4580_typed_pattern_followup_fail;
  typedef int row_t [2];
  typedef int row3_t [3];
  typedef byte byte_t [2];
  row_t R = '{1, 2};
  row3_t R3 = '{1, 2, 3};
  byte_t E = '{1, 2};

  initial begin
    $display("%b", R == row3_t'{1, 2, 3});
    $display("%b", R == byte_t'{1, 2});
  end
endmodule
