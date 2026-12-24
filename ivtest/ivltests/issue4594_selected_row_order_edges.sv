// IEEE 1800-2017/2023 7.4.5, 7.12.2: selected-row ordering methods must
// ignore x/z and out-of-range row indices, support runtime row indices,
// and honor declared element signedness and non-zero row lower bounds.
module issue4594_selected_row_order_edges #(parameter bit ENABLE = 1);
  int a[2][3] = '{'{9, -2, 4}, '{7, 1, -5}};
  int unsigned u[2][3] = '{'{3, 32'h8000_0000, 1}, '{5, 4, 2}};
  int b[2][2:4] = '{'{5, 1, 3}, '{7, 2, 4}};
  int errors = 0;

  task automatic check(input string name, input int got, input int exp);
    if (got !== exp) begin
      $display("FAIL %s got=%0d exp=%0d", name, got, exp);
      errors = errors + 1;
    end
  endtask

  task automatic check_u(input string name, input int unsigned got, input int unsigned exp);
    if (got !== exp) begin
      $display("FAIL %s got=%0h exp=%0h", name, got, exp);
      errors = errors + 1;
    end
  endtask

  task automatic reset_a;
    a[0][0] = 9; a[0][1] = -2; a[0][2] = 4;
    a[1][0] = 7; a[1][1] = 1;  a[1][2] = -5;
  endtask

  task automatic check_a_original;
    check("orig-a00", a[0][0], 9);  check("orig-a01", a[0][1], -2);
    check("orig-a02", a[0][2], 4);  check("orig-a10", a[1][0], 7);
    check("orig-a11", a[1][1], 1);  check("orig-a12", a[1][2], -5);
  endtask

  initial begin
    int oi;
    integer xi;
    int bi;
    int ui;

    // Constant row selections on rows of three, with negative values.
    a[0].sort();
    check("sort-a00", a[0][0], -2); check("sort-a01", a[0][1], 4);
    check("sort-a02", a[0][2], 9);  check("sort-a10", a[1][0], 7);
    check("sort-a11", a[1][1], 1);  check("sort-a12", a[1][2], -5);

    a[0].rsort();
    check("rsort-a00", a[0][0], 9); check("rsort-a01", a[0][1], 4);
    check("rsort-a02", a[0][2], -2); check("rsort-a10", a[1][0], 7);

    a[0].reverse();
    check("rev-a00", a[0][0], -2); check("rev-a01", a[0][1], 4);
    check("rev-a02", a[0][2], 9);  check("rev-a12", a[1][2], -5);

    a[0].shuffle();
    a[0].sort();
    check("shuf-a00", a[0][0], -2); check("shuf-a01", a[0][1], 4);
    check("shuf-a02", a[0][2], 9);  check("shuf-a10", a[1][0], 7);
    check("shuf-a11", a[1][1], 1);  check("shuf-a12", a[1][2], -5);

    // Runtime row indices for every ordering method.
    reset_a();
    for (int i = 0; i < 2; i++) a[i].sort();
    check("var-sort-a00", a[0][0], -2); check("var-sort-a01", a[0][1], 4);
    check("var-sort-a02", a[0][2], 9);  check("var-sort-a10", a[1][0], -5);
    check("var-sort-a11", a[1][1], 1);  check("var-sort-a12", a[1][2], 7);

    reset_a();
    for (int i = 0; i < 2; i++) a[i].rsort();
    check("var-rsort-a00", a[0][0], 9); check("var-rsort-a01", a[0][1], 4);
    check("var-rsort-a02", a[0][2], -2); check("var-rsort-a10", a[1][0], 7);
    check("var-rsort-a11", a[1][1], 1);  check("var-rsort-a12", a[1][2], -5);

    reset_a();
    for (int i = 0; i < 2; i++) a[i].reverse();
    check("var-rev-a00", a[0][0], 4);  check("var-rev-a01", a[0][1], -2);
    check("var-rev-a02", a[0][2], 9);  check("var-rev-a10", a[1][0], -5);
    check("var-rev-a11", a[1][1], 1);  check("var-rev-a12", a[1][2], 7);

    reset_a();
    for (int i = 0; i < 2; i++) a[i].shuffle();
    for (int i = 0; i < 2; i++) a[i].sort();
    check("var-shuf-a00", a[0][0], -2); check("var-shuf-a01", a[0][1], 4);
    check("var-shuf-a02", a[0][2], 9);  check("var-shuf-a10", a[1][0], -5);
    check("var-shuf-a11", a[1][1], 1);  check("var-shuf-a12", a[1][2], 7);

    // x/z and out-of-range row indices are writes that do nothing.
    reset_a();
    a[1'bx].sort();
    a[1'bz].rsort();
    xi = 1'bx;
    a[xi].reverse();
    a[2].sort();
    a[-1].reverse();
    oi = 2;
    a[oi].sort();
    oi = -1;
    a[oi].rsort();
    if (ENABLE)
      a[2].sort();
    check_a_original();

    // Non-zero row lower bound.
    b[0].sort();
    check("b-sort-2", b[0][2], 1); check("b-sort-3", b[0][3], 3);
    check("b-sort-4", b[0][4], 5); check("b-sort-sib2", b[1][2], 7);
    check("b-sort-sib3", b[1][3], 2); check("b-sort-sib4", b[1][4], 4);
    bi = 0;
    b[bi].rsort();
    check("b-rsort-2", b[0][2], 5); check("b-rsort-3", b[0][3], 3);
    check("b-rsort-4", b[0][4], 1); check("b-rsort-sib2", b[1][2], 7);
    check("b-rsort-sib3", b[1][3], 2); check("b-rsort-sib4", b[1][4], 4);

    // Unsigned elements sort in unsigned order, including 32'h8000_0000.
    u[0].sort();
    check_u("u-sort-0", u[0][0], 1);
    check_u("u-sort-1", u[0][1], 3);
    check_u("u-sort-2", u[0][2], 32'h8000_0000);
    check_u("u-sort-sib0", u[1][0], 5);
    check_u("u-sort-sib1", u[1][1], 4);
    check_u("u-sort-sib2", u[1][2], 2);
    u[0].rsort();
    check_u("u-rsort-0", u[0][0], 32'h8000_0000);
    check_u("u-rsort-1", u[0][1], 3);
    check_u("u-rsort-2", u[0][2], 1);
    ui = 0;
    u[ui].reverse();
    check_u("u-rev-0", u[0][0], 1);
    check_u("u-rev-1", u[0][1], 3);
    check_u("u-rev-2", u[0][2], 32'h8000_0000);
    check_u("u-rev-sib0", u[1][0], 5);

    if (errors == 0)
      $display("PASSED");
  end
endmodule
