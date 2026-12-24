// IEEE 1800-2017/2023 7.12.2: fixed-size arrays support keyed sort/rsort
// with a with-clause key expression.
module issue4597_fixed_array_sort_with;
  int a[4];

  initial begin
    a = '{2, 8, 5, 1};
    a.sort with (item % 5);
    $display("a=%p", a);
    a = '{1, 2, 3, 4};
    a.sort with (-item);
    $display("rev=%p", a);
    a.rsort with (-item);
    $display("asc=%p", a);
    a = '{30, -10, 40, 20};
    a.sort with (item);
    $display("signed=%p", a);
  end
endmodule
