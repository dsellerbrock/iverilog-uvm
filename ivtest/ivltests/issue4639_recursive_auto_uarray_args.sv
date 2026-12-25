// Issue #4639: recursive automatic functions must keep their real, string,
// class-handle, int and unpacked-struct fixed unpacked-array arguments.
module issue4639_recursive_auto_uarray_args;
  typedef struct { int a; int b; } pair_t;
  class box_t;
    int v;
    function new(int q); v = q; endfunction
  endclass

  real xr[2];
  string xs[2];
  int xi[2];
  pair_t xt[2];
  box_t xc[2];

  function automatic int fr(real a[2], int d, int chg);
    if (chg) a[0] = 99.5;
    if (d > 0) return fr(a, d - 1, 0);
    $display("FR %g %g", a[0], a[1]);
    return 0;
  endfunction

  function automatic int fs(string a[2], int d, int chg);
    if (chg) a[0] = "changed";
    if (d > 0) return fs(a, d - 1, 0);
    $display("FS %s %s", a[0], a[1]);
    return 0;
  endfunction

  function automatic int fi(int a[2], int d, int chg);
    if (chg) a[0] = 99;
    if (d > 0) return fi(a, d - 1, 0);
    $display("FI %0d %0d", a[0], a[1]);
    return 0;
  endfunction

  function automatic int ft(pair_t a[2], int d, int chg);
    if (chg) a[0].a = 77;
    if (d > 0) return ft(a, d - 1, 0);
    $display("FT %0d %0d", a[0].a, a[1].b);
    return 0;
  endfunction

  function automatic int fc(box_t a[2], int d, int chg);
    if (chg) a[0] = null;
    if (d > 0) return fc(a, d - 1, 0);
    $display("FC %0d %0d",
             a[0] == null ? -1 : a[0].v,
             a[1] == null ? -1 : a[1].v);
    return 0;
  endfunction

  int r;
  initial begin
    xr[0] = 1.5; xr[1] = 2.5;
    xs[0] = "aa"; xs[1] = "bb";
    xi[0] = 3; xi[1] = 4;
    xt[0] = '{1, 2}; xt[1] = '{5, 6};
    xc[0] = new(11); xc[1] = new(22);

    for (int d = 0; d <= 2; d += 1) begin
      r = fr(xr, d, 0);
      r = fs(xs, d, 0);
      r = fi(xi, d, 0);
      r = ft(xt, d, 0);
      r = fc(xc, d, 0);
    end

    r = fr(xr, 2, 1);
    r = fs(xs, 2, 1);
    r = fi(xi, 2, 1);
    r = ft(xt, 2, 1);
    r = fc(xc, 2, 1);
    $display("CALLER %g %s %0d %0d %0d",
             xr[0], xs[0], xi[0], xt[0].a,
             xc[0] == null ? -1 : xc[0].v);
  end
endmodule
