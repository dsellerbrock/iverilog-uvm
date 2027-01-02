// IEEE 1800-2023 19.4.1: extension coverpoint, bin, and cross iff guards
// using derived-class properties work through direct and base-class handles.
class base_c;
  bit a, b;
  covergroup cg;
    a_cp: coverpoint a { bins one = {1}; }
    b_cp: coverpoint b { bins one = {1}; }
  endgroup
  function new; cg = new; endfunction
endclass

class derived_c extends base_c;
  logic d, en;
  covergroup extends cg;
    cp_guard: coverpoint d iff (d && en) { bins one = {1}; }
    bin_guard_cp: coverpoint d { bins one = {1} iff (d && en); }
    cross_guard: cross a_cp, b_cp iff (d && en);
  endgroup : cg
endclass

module test;
  derived_c item, item2;
  base_c h, h2;
  int errors = 0;

  task automatic check(string what, real got, real want);
    if (got < want - 0.01 || got > want + 0.01) begin
      errors += 1;
      $display("FAILED %s: %0.2f, expected %0.2f", what, got, want);
    end
  endtask

  initial begin
    item = new; h = item;
    item.a = 1; item.b = 1; item.d = 1; item.en = 0;
    item.cg.sample();
    check("direct cp masked", item.cg.cp_guard.get_inst_coverage(), 0.0);
    check("direct bin masked", item.cg.bin_guard_cp.get_inst_coverage(), 0.0);
    check("direct cross masked", item.cg.cross_guard.get_inst_coverage(), 0.0);
    item.en = 1;
    item.cg.sample();
    check("direct cp enabled", item.cg.cp_guard.get_inst_coverage(), 100.0);
    check("direct bin enabled", item.cg.bin_guard_cp.get_inst_coverage(), 100.0);
    check("direct cross enabled", item.cg.cross_guard.get_inst_coverage(), 100.0);
    item.en = 1'bx;
    item.cg.sample();
    check("direct cp x", item.cg.cp_guard.get_inst_coverage(), 100.0);
    check("direct bin x", item.cg.bin_guard_cp.get_inst_coverage(), 100.0);
    check("direct cross x", item.cg.cross_guard.get_inst_coverage(), 100.0);

    item2 = new; h2 = item2;
    item2.a = 1; item2.b = 1; item2.d = 1; item2.en = 0;
    h2.cg.sample();
    check("base cp masked", item2.cg.cp_guard.get_inst_coverage(), 0.0);
    check("base bin masked", item2.cg.bin_guard_cp.get_inst_coverage(), 0.0);
    check("base cross masked", item2.cg.cross_guard.get_inst_coverage(), 0.0);
    item2.en = 1;
    h2.cg.sample();
    check("base cp enabled", item2.cg.cp_guard.get_inst_coverage(), 100.0);
    check("base bin enabled", item2.cg.bin_guard_cp.get_inst_coverage(), 100.0);
    check("base cross enabled", item2.cg.cross_guard.get_inst_coverage(), 100.0);
    item2.en = 1'bz;
    h2.cg.sample();
    check("base cp z", item2.cg.cp_guard.get_inst_coverage(), 100.0);
    check("base bin z", item2.cg.bin_guard_cp.get_inst_coverage(), 100.0);
    check("base cross z", item2.cg.cross_guard.get_inst_coverage(), 100.0);

    if (errors == 0) $display("PASSED");
  end
endmodule
