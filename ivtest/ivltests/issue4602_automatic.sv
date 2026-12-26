// IEEE 1800-2017/2023 6.21: a class property of an automatic handle is an
// automatic variable and cannot be a $monitor argument.
module issue4602_automatic;
  class C; real r; endclass
  initial begin
    automatic C c = new;
    $monitor("auto %g", c.r);
    #1 c.r = 1.0;
    #1;
  end
endmodule
