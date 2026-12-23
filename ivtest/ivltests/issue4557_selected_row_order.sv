// IEEE 1800-2017/2023 7.12.2: ordering methods operate on a selected
// one-dimensional fixed unpacked-array row without changing siblings.
module issue4557_selected_row_order;
  typedef int row_t[2];
  int a[2][2] = '{'{4, 1}, '{3, 2}};
  int m[2][2][2] = '{'{'{8, 7}, '{6, 5}}, '{'{4, 1}, '{3, 2}}};
  row_t rows[2] = '{'{9, 6}, '{5, 7}};
  int errors = 0;

  task automatic check(input string name, input int got, input int exp);
    if (got !== exp) begin
      $display("FAIL %s got=%0d exp=%0d", name, got, exp);
      errors = errors + 1;
    end
  endtask

  initial begin
    a[0].sort();
    check("a0-sort-0", a[0][0], 1);
    check("a0-sort-1", a[0][1], 4);

    a[0].rsort();
    check("a0-rsort-0", a[0][0], 4);
    check("a0-rsort-1", a[0][1], 1);

    a[0].reverse();
    check("a0-reverse-0", a[0][0], 1);
    check("a0-reverse-1", a[0][1], 4);

    a[0].shuffle();
    a[0].sort();
    check("a0-shuffle-sort-0", a[0][0], 1);
    check("a0-shuffle-sort-1", a[0][1], 4);
    check("a1-untouched-0", a[1][0], 3);
    check("a1-untouched-1", a[1][1], 2);

    m[1][0].sort();
    check("m10-sort-0", m[1][0][0], 1);
    check("m10-sort-1", m[1][0][1], 4);
    check("m11-untouched-0", m[1][1][0], 3);
    check("m11-untouched-1", m[1][1][1], 2);
    check("m00-untouched-0", m[0][0][0], 8);
    check("m00-untouched-1", m[0][0][1], 7);

    rows[0].rsort();
    check("rows0-rsort-0", rows[0][0], 9);
    check("rows0-rsort-1", rows[0][1], 6);
    check("rows1-untouched-0", rows[1][0], 5);
    check("rows1-untouched-1", rows[1][1], 7);

    if (errors == 0)
      $display("PASSED");
  end
endmodule
