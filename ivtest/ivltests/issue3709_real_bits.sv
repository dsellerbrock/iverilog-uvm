// $bits of a real is 64 (a C double), of a shortreal 32 (a C float), and
// of a realtime 64 (IEEE 1800-2017/2023 6.12, 20.5). The variable form and
// the type form must agree, and the type form must be accepted.

module issue3709_real_bits;
  real r;
  shortreal s;
  realtime rt;
  int i;
  logic [7:0] b;

  initial begin
    r = 1.5;
    s = 1.5;
    rt = 2.5;
    $display("var  %0d %0d %0d", $bits(r), $bits(s), $bits(rt));
    $display("type %0d %0d %0d", $bits(real), $bits(shortreal),
             $bits(realtime));
    $display("expr %0d", $bits(1.5));
    $display("ctrl %0d %0d", $bits(i), $bits(b));
    $finish(0);
  end
endmodule
