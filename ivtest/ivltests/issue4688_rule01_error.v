interface bus_if; logic a; task automatic peek(); a = t.dut_sig; endtask endinterface
class c; virtual bus_if v; endclass
module t; logic dut_sig = 1; bus_if b(); c o = new; initial begin o.v = b; o.v.peek(); $display("ok %0d", o.v.a); end endmodule
