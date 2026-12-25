// IEEE 1800-2017/2023 7.4.5: a class property index wider than 32 bits must
// be range-checked without truncating the high bits.
module issue4602_wide_index;
  class C; int d[]; endclass
  C c = new;
  initial begin
    c.d = new[2];
    c.d[0] = 7;
    c.d[1] = 8;
    $display("wide=%0d", c.d[64'h1_0000_0000]);
  end
endmodule
