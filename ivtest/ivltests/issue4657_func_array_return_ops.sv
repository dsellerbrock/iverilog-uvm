module issue4657_func_array_return_ops;
  typedef int arr_t[2];

  function automatic arr_t add_const(input int d);
    add_const[0] = d;
    add_const[1] = 0;
    add_const[0] += 1;
    add_const[0] = add_const[0] + 1;
  endfunction

  function automatic arr_t post_inc(input int d);
    post_inc[0] = d;
    post_inc[1] = 0;
    post_inc[0]++;
  endfunction

  function automatic arr_t var_index(input int d);
    int i = 0;
    var_index[0] = d;
    var_index[1] = 0;
    var_index[i] += 1;
  endfunction

  function automatic arr_t part_select(input logic [31:0] d);
    part_select[0] = d;
    part_select[1] = 0;
    part_select[0][7:0] += 8'd1;
  endfunction

  function automatic arr_t local_return(input int d);
    arr_t x;
    x[0] = d;
    x[1] = 3;
    return x;
  endfunction

  function automatic int recursive(input int n);
    int a[2];
    if (n <= 1) begin
      a[0] = 1;
      a[1] = 0;
      a[0] += 1;
      return a[0] + a[1];
    end
    a[0] = n;
    a[1] = recursive(n - 1);
    return a[0] + a[1];
  endfunction

  typedef real rarr_t[2];
  function automatic rarr_t real_ops(input real d);
    real_ops[0] = d;
    real_ops[1] = 0.0;
    real_ops[0] += 1.0;
    real_ops[0] = real_ops[0] + 0.5;
  endfunction

  typedef string sarr_t[2];
  function automatic sarr_t string_ops(input string d);
    string_ops[0] = d;
    string_ops[1] = "x";
    string_ops[0] = {string_ops[0], "!"};
    string_ops[0][0] = "Q";
    string_ops[0][1] += 1;
  endfunction

  class C;
    int v;
  endclass

  typedef C carr_t[2];
  function automatic carr_t class_ops(input int d);
    C c = new;
    c.v = d;
    class_ops[0] = c;
    class_ops[1] = null;
    class_ops[0].v += 1;
    class_ops[0].v = class_ops[0].v + 1;
  endfunction

  arr_t a;
  rarr_t r;
  sarr_t s;
  carr_t c;

  initial begin
    a = add_const(4);
    if (a[0] != 6 || a[1] != 0) $fatal(1, "add_const %0d %0d", a[0], a[1]);
    a = post_inc(4);
    if (a[0] != 5 || a[1] != 0) $fatal(1, "post_inc %0d %0d", a[0], a[1]);
    a = var_index(4);
    if (a[0] != 5 || a[1] != 0) $fatal(1, "var_index %0d %0d", a[0], a[1]);
    a = part_select(32'h0000_0104);
    if (a[0] != 32'h0000_0105 || a[1] != 0)
      $fatal(1, "part_select %0h %0d", a[0], a[1]);
    a = local_return(7);
    if (a[0] != 7 || a[1] != 3) $fatal(1, "local_return %0d %0d", a[0], a[1]);
    if (recursive(3) != 7) $fatal(1, "recursive %0d", recursive(3));
    r = real_ops(4.5);
    if (r[0] != 6.0 || r[1] != 0.0) $fatal(1, "real_ops %0f %0f", r[0], r[1]);
    s = string_ops("ab");
    if (s[0] != "Qc!" || s[1] != "x") $fatal(1, "string_ops %s %s", s[0], s[1]);
    c = class_ops(4);
    if (c[0].v != 6 || c[1] != null) $fatal(1, "class_ops %0d %0d", c[0].v, c[1] == null);
    $display("PASSED");
    $finish(0);
  end
endmodule
