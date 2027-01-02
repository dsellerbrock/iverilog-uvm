interface k_if; int k[string]; endinterface
class c; virtual k_if v; function void go(); foreach (v.k[n]) $display("ok %s %0d", n, v.k[n]); endfunction endclass
module t; k_if i(); c o = new; initial begin i.k["x"] = 5; o.v = i; o.go(); $display("PASSED"); end endmodule
