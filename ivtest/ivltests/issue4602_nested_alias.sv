// IEEE 1800-2017/2023 21.2.3: a nested class property changes through an
// alias handle and $monitor must re-display the changed value.
module issue4602_nested_alias;
  class Inner;
    int x;
    real r;
    string s;
  endclass
  class Outer; Inner in; endclass
  Outer o = new;
  initial begin
    o.in = new;
    o.in.x = 1;
    o.in.r = 1.5;
    o.in.s = "a";
    $monitor("alias %0d %g %s", o.in.x, o.in.r, o.in.s);
    #1 begin Inner a; a = o.in; a.x = 5; end
    #1 begin Inner b; b = o.in; b.r = 2.5; end
    #1 begin Inner d; d = o.in; d.s = "b"; end
    #1;
  end
endmodule
