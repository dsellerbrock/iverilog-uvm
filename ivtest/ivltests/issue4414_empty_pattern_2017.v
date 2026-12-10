/* IEEE 1800-2017 10.9 requires a member in an assignment pattern.  Stock
   UVM returns the memberless '{} form for an empty container, so accept it
   and keep its historical empty-container meaning. */
module top;
  int a[string];
  typedef int map_t[string];
  map_t b;

  initial begin
    a["x"] = 1;
    b["y"] = 2;
    a = '{};
    b = map_t'{};
    if (a.num() != 0 || b.num() != 0)
      $fatal(1, "empty assignment pattern did not clear the maps");
    $display("PASSED");
  end
endmodule
