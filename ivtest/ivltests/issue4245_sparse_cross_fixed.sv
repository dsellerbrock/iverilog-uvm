// Issue #4245: sparse crosses over large fixed-size bin arrays must split
// dimensions analytically in bin-index space, including carving, duplicate
// occurrences and remainder bins, and leave unsized value-keyed crosses
// unchanged.
module issue4245_sparse_cross_fixed;
  int failures = 0;
  int v, nv;
  bit w;
  longint a, b;

  covergroup cg_fixed;
    option.per_instance = 1;
    cp: coverpoint v { bins f[20000000] = {[0:39999999]}; }
    cq: coverpoint w;
    x: cross cp, cq { bins lo = binsof(cp) intersect {[100:200]}; }
  endgroup

  covergroup cg_carve;
    option.per_instance = 1;
    cp: coverpoint v { bins f[20000000] = {[0:39999999]};
                       ignore_bins cut = {[100:200]}; }
    cq: coverpoint w;
    x: cross cp, cq { bins lo = binsof(cp) intersect {[100:200]}; }
  endgroup

  covergroup cg_remainder;
    option.per_instance = 1;
    cp: coverpoint v { bins f[20000000] = {[0:40000001]}; }
    cq: coverpoint w;
    x: cross cp, cq { bins last = binsof(cp) intersect {40000001}; }
  endgroup

  covergroup cg_duplicate;
    option.per_instance = 1;
    cp: coverpoint nv { bins f[20000000] = {[0:19999999], [0:19999999]}; }
    cq: coverpoint w;
    x: cross cp, cq { bins zero = binsof(cp) intersect {0}; }
  endgroup

  covergroup cg_unsized;
    option.per_instance = 1;
    ca: coverpoint a { bins x[] = {[0:19999999]}; }
    cb: coverpoint b { bins y[] = {[0:1]}; }
    x: cross ca, cb { bins lo = binsof(ca) intersect {[100:200]}; }
  endgroup

  task automatic check(string what, real got, real want);
    real tol = want * 1.0e-9;
    if (got < want - tol || got > want + tol) begin
      $display("FAILED %s = %.17g want %.17g", what, got, want);
      failures++;
    end
  endtask

  cg_fixed gf;
  cg_carve gc;
  cg_remainder gr;
  cg_duplicate gd;
  cg_unsized gu;
  initial begin
    gf = new;
    gc = new;
    gr = new;
    gd = new;
    gu = new;

    // A named bin claims 51 fixed bins in cp (102 tuples with cq).
    v = 150; w = 0; gf.sample();
    v = 1000; w = 0; gf.sample();
    check("fixed", gf.x.get_inst_coverage(), 100.0 * 2.0 / 39999899.0);

    // Carved values cannot be selected by the named bin.  The ignore bin
    // removes 50 fixed bins (100 cross tuples); the automatic universe
    // has 39999900 tuples and the carved-only selector claims none.
    v = 150; w = 0; gc.sample();
    v = 1000; w = 0; gc.sample();
    check("carve", gc.x.get_inst_coverage(), 100.0 * 1.0 / 39999900.0);

    // The remainder bin holds four values and is still selected exactly.
    v = 40000001; w = 0; gr.sample();
    v = 1000; w = 0; gr.sample();
    check("remainder", gr.x.get_inst_coverage(), 100.0 * 2.0 / 39999999.0);

    // Value 0 occurs twice and maps to two distinct fixed bins.
    nv = 5; w = 0; gd.sample();
    check("duplicate", gd.x.get_inst_coverage(), 100.0 * 2.0 / 39999997.0);

    // Unsized value-keyed control: named bin claims 101*2 tuples.
    a = 150; b = 0; gu.sample();
    a = 1000; b = 0; gu.sample();
    check("unsized", gu.x.get_inst_coverage(), 100.0 * 2.0 / 39999799.0);

    if (failures == 0) $display("PASSED");
    else $display("FAILED %0d", failures);
  end
endmodule
