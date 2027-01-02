// Issue #4064: Evaluate derived covergroup sample values in their declaring
// class. Covers 4-state direct values and expressions, wide bins, named/default
// sample formals shadowing class members, base handles, base methods, retained
// base cross overrides, and three-level extension covergroups.
class base_c;
  bit a, b;
  covergroup cg with function sample(bit en = 1'b1, int n = 2);
    base_a: coverpoint a { bins zero = {0}; bins one = {1}; }
    base_b: coverpoint b { bins zero = {0}; bins one = {1}; }
    base_cross: cross base_a, base_b;
  endgroup
  function new; cg = new; endfunction
  function void smp(bit e); cg.sample(e); endfunction
endclass

class derived_c extends base_c;
  logic [3:0] state;
  logic [95:0] wide_v;
  logic [3:0] calc;
  bit en;
  int n;
  covergroup extends cg;
    base_a: coverpoint a { bins one = {1}; }
    four: coverpoint state {
      bins zero = {0}; bins one = {1};
      bins bx = {4'bxxxx}; bins bz = {4'bzzzz};
    }
    wide: coverpoint wide_v {
      bins low = {96'd1};
      bins high = {96'd18446744073709551617};
    }
    expr: coverpoint calc + 1 { bins two = {2}; bins four = {4}; }
    named: coverpoint n + calc {
      bins zero = {0}; bins two = {2}; bins three = {3}; bins five = {5};
    }
    guard_cp: coverpoint state iff (en) { bins one = {1}; }
  endgroup : cg
  function new; super.new(); endfunction
endclass

class grand_c extends derived_c;
  bit g;
  covergroup extends cg;
    grand: coverpoint g iff (en && g) { bins one = {1}; }
  endgroup : cg
  function new; super.new(); endfunction
endclass

module test;
  derived_c item, via_base_item;
  grand_c gitem;
  base_c h, gh;
  int errors = 0;
  bit d; bit en; int n; // caller names shadow class members

  task automatic check(string what, real got, real want);
    if (got < want - 0.01 || got > want + 0.01) begin
      errors += 1;
      $display("FAILED %s: %0.2f, expected %0.2f", what, got, want);
    end
  endtask

  initial begin
    // Direct derived call, inherited cross override retained, default+caller names.
    item = new; h = item;
    item.a = 0; item.b = 0; item.state = 4'd0; item.calc = 4'd0; item.wide_v = 96'd1;
    item.en = 0; item.n = 99; d = 0; en = 1; n = 0;
    item.cg.sample(.en(d), .n(n));
    check("direct four zero", item.cg.four.get_inst_coverage(), 25.0);
    check("direct wide low", item.cg.wide.get_inst_coverage(), 50.0);
    check("direct expr zero", item.cg.expr.get_inst_coverage(), 0.0);
    check("direct named caller name", item.cg.named.get_inst_coverage(), 25.0);
    check("direct guard masked", item.cg.guard_cp.get_inst_coverage(), 0.0);
    check("override base_a", item.cg.base_a.get_inst_coverage(), 0.0);
    check("base cross retained", item.cg.base_cross.get_inst_coverage(), 25.0);
    check("direct zero initial", item.cg.get_inst_coverage() > 0.0, 1.0);

    // Base-class handle: numeric, X and Z source values plus wide high bin.
    item.a = 1; item.b = 1; item.state = 4'd1; item.calc = 4'd1;
    item.wide_v = 96'd18446744073709551617; item.en = 1; item.n = 5;
    h.cg.sample(1'b1, 1);
    check("base four one", item.cg.four.get_inst_coverage(), 50.0);
    check("base wide high", item.cg.wide.get_inst_coverage(), 100.0);
    check("base expr two", item.cg.expr.get_inst_coverage(), 50.0);
    check("base named", item.cg.named.get_inst_coverage(), 50.0);
    check("base guard enabled", item.cg.guard_cp.get_inst_coverage(), 100.0);
    item.state = 4'bxxxx;
    h.cg.sample(1'b0, 3);
    check("base four x", item.cg.four.get_inst_coverage(), 75.0);
    // Base-class method with default n = 2.
    item.state = 4'bzzzz; item.calc = 4'd1;
    item.smp(1'b1);
    check("method four z", item.cg.four.get_inst_coverage(), 100.0);
    check("method named default", item.cg.named.get_inst_coverage(), 75.0);

    // Grandchild direct and base-handle sampling.
    gitem = new; gh = gitem;
    gitem.g = 1; gitem.en = 1; gitem.state = 4'd1;
    gitem.calc = 4'd0; gitem.wide_v = 96'd1;
    gitem.cg.sample(.en(1'b1), .n(1));
    check("grand guard direct", gitem.cg.grand.get_inst_coverage(), 100.0);
    gitem.g = 0; gitem.en = 0;
    gh.cg.sample(1'b0, 1);
    check("grand guard base masked", gitem.cg.grand.get_inst_coverage(), 100.0);

    // Base method and base handle with a fresh object must not reuse old payload.
    via_base_item = new; gh = via_base_item;
    via_base_item.a = 1; via_base_item.b = 1;
    via_base_item.state = 4'd1; via_base_item.calc = 4'd1;
    via_base_item.wide_v = 96'd1; via_base_item.en = 1;
    gh.cg.sample();
    check("base default named", via_base_item.cg.named.get_inst_coverage(), 25.0);
    check("base default guard", via_base_item.cg.guard_cp.get_inst_coverage(), 100.0);

    if (errors == 0) $display("PASSED");
  end
endmodule
