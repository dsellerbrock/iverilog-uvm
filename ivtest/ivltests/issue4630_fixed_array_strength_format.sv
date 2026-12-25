// IEEE 1800-2017/2023 21.2.1.2: %v displays strength and is not defined
// for a fixed unpacked array. Each array must take the normal
// incompatible-value warning path instead of aborting vvp.
module issue4630_fixed_array_strength_format;
  int ia[2] = '{1, 2};
  byte ba[2] = '{3, 4};
  string sa[2] = '{"aa", "bb"};
  real ra[2] = '{1.5, 2.5};

  initial begin
    $display("int=[%v]", ia);
    $display("byte=[%v]", ba);
    $display("string=[%v]", sa);
    $display("real=[%v]", ra);
    $write("[%v]", ia);
    $display;
  end
endmodule
