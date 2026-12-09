/* IEEE 1800-2023 10.9: an assignment pattern needs a member expression. */
module top;
  int a[string];
  typedef int map_t[string];
  map_t b;

  initial begin
    a = '{};         // rejected
    b = map_t'{};    // rejected
  end
endmodule
