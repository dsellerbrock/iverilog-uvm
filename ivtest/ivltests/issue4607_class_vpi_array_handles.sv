class Inner;
  int x[2];
  real r[2];
  string s[2];
endclass

class C;
  int a[4:5];
  int q[$];
  int d[];
  int as[string];
  Inner inner;
endclass

module top;
  C c;
  initial begin
    c = new;
    c.a = '{10, 11};
    c.q = '{20, 21};
    c.d = new[2];
    c.d = '{30, 31};
    c.as["k"] = 40;
    c.inner = new;
    c.inner.x = '{50, 51};
    c.inner.r = '{1.25, 2.5};
    c.inner.s = '{"aa", "bb"};
    $vpi_class_array_cases;
    $display("after a=%p q=%p d=%p x=%p r=%p s=%p",
             c.a, c.q, c.d, c.inner.x, c.inner.r, c.inner.s);
    $finish;
  end
endmodule
