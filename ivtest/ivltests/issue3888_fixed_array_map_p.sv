// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p of a module-scope fixed
// unpacked array whose element is an associative array prints each element as
// its own assignment pattern, and the element prints on its own too.
module issue3888_fixed_array_map_p;
  int fa[2][string];
  int ai[2][int];

  initial begin
    fa[0]["a"] = 1;
    fa[1]["b"] = 2;
    ai[0][7] = 3;
    ai[1][9] = 4;
    $display("fa=%p", fa);
    $display("elem=%p", fa[0]);
    $display("ai=%p", ai);
    $display("size=%0d", fa[0].size());
  end
endmodule
