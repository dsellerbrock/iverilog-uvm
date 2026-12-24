// IEEE 1800-2017/2023 13.5.2: a const ref actual may be a variable or an
// unpacked element, including elements of typedef'd fixed arrays and mixed
// dynamic/fixed array dimensions.
module issue4555_const_ref_nested_array;
  typedef int arr_t[2];
  typedef int row_t[3];

  function automatic int cid(const ref int x);
    return x;
  endfunction

  arr_t a = '{11, 22};
  int desc[1:2] = '{33, 44};
  int d[][2] = '{ '{5, 6} };
  row_t rows[] = '{ '{1, 2, 9} };
  int errors = 0;

  task automatic check(input string name, input int got, input int exp);
    if (got !== exp) begin
      $display("FAIL %s got=%0d exp=%0d", name, got, exp);
      errors = errors + 1;
    end
  endtask

  initial begin
    check("typedef-fixed", cid(a[1]), 22);
    check("descending-fixed", cid(desc[2]), 44);
    check("dynamic-fixed-scalar", cid(d[0][1]), 6);
    check("typedef-row-dynamic", cid(rows[0][2]), 9);

    if (errors == 0)
      $display("PASSED");
  end
endmodule
