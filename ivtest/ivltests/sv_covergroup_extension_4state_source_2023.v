// IEEE 1800-2023 19.4.1: extension coverpoint expressions must evaluate
// in the declaring class for direct, base-handle, and base-method samples.
class base_c;
  bit a;
  covergroup cg with function sample(bit en = 1'b1);
    base_cp: coverpoint a;
  endgroup
  function new; cg = new; endfunction
  function void smp(bit e); cg.sample(e); endfunction
endclass

class derived_c extends base_c;
  logic [1:0] d;
  covergroup extends cg;
    extension_cp: coverpoint d + 1 { bins two = {2}; bins four = {4}; }
  endgroup : cg
  function new; super.new(); endfunction
endclass

module test;
  derived_c item, item2;
  base_c h;
  int errors = 0;

  task automatic check(string what, real got, real want);
    if (got < want - 0.01 || got > want + 0.01) begin
      errors += 1;
      $display("FAILED %s: %0.2f, expected %0.2f", what, got, want);
    end
  endtask

  initial begin
    item = new; h = item;
    item.a = 1; item.d = 2'd1;
    item.cg.sample();
    check("direct d+1=2", item.cg.extension_cp.get_inst_coverage(), 50.0);
    item.d = 2'd3;
    h.cg.sample(1'b1);
    check("base handle d+1=4", item.cg.extension_cp.get_inst_coverage(), 100.0);

    item2 = new;
    item2.a = 1; item2.d = 2'd1;
    item2.smp(1'b1);
    check("base method d+1=2", item2.cg.extension_cp.get_inst_coverage(), 50.0);

    if (errors == 0) $display("PASSED");
  end
endmodule
