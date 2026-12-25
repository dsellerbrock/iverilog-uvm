// IEEE 1800-2017/2023 21.2.1: default and radix display of fixed real and
// shortreal array elements print the real value like real variables.
module issue4619_fixed_real_array_display;
  real ra[2];
  shortreal sa[1];

  initial begin
    ra[0] = 1.5;
    ra[1] = -0.25;
    sa[0] = 2.5;
    $display(ra[0]);
    $display(ra[1]);
    $display(sa[0]);
    $displayh(ra[0]);
    $displayb(ra[0]);
    $displayo(ra[0]);
    $displayh(sa[0]);
    $display("%p", ra);
  end
endmodule
