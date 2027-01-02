package p; parameter string L[] = {"x", "y"}; endpackage
class c; int a[string]; function new(); import p::*; endfunction
  function void go(); foreach (p::L[i]) a[p::L[i]] = i + 1; endfunction endclass
module t; c o = new; initial begin o.go(); $display("ok %0d %0d", o.a["x"], o.a["y"]); $display("PASSED"); end endmodule
