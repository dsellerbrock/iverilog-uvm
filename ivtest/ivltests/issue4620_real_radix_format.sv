// IEEE 1800-2017/2023 21.2.1: radix formats of real values use the same
// rounded integer conversion for variables and fixed-array elements.
module issue4620_real_radix_format;
  real r;
  real ra[2];
  shortreal sa[1];

  initial begin
    r = 1.5;
    ra[0] = 1.5;
    ra[1] = -1.5;
    sa[0] = 2.5;
    $display("%o", r);
    $display("%h %h %h", ra[0], ra[1], sa[0]);
    $display("%b %b %b", ra[0], ra[1], sa[0]);
    $display("%o %o %o", ra[0], ra[1], sa[0]);
  end
endmodule
