// Issue #4255: sparse cross selector evaluation uses exact set operations
// on an ordered decision DAG instead of walking the Cartesian product of
// per-axis selector classes.
module issue4255_sparse_cross_dag;
  int failures = 0;
  int v[0:15];
  int s0, s1;

  covergroup cg_big(int lo, int hi);
    option.per_instance = 1;
    cp0: coverpoint v[0] { bins b[] = {[lo:hi]}; }
    cp1: coverpoint v[1] { bins b[] = {[lo:hi]}; }
    cp2: coverpoint v[2] { bins b[] = {[lo:hi]}; }
    cp3: coverpoint v[3] { bins b[] = {[lo:hi]}; }
    cp4: coverpoint v[4] { bins b[] = {[lo:hi]}; }
    cp5: coverpoint v[5] { bins b[] = {[lo:hi]}; }
    cp6: coverpoint v[6] { bins b[] = {[lo:hi]}; }
    cp7: coverpoint v[7] { bins b[] = {[lo:hi]}; }
    cp8: coverpoint v[8] { bins b[] = {[lo:hi]}; }
    cp9: coverpoint v[9] { bins b[] = {[lo:hi]}; }
    cp10: coverpoint v[10] { bins b[] = {[lo:hi]}; }
    cp11: coverpoint v[11] { bins b[] = {[lo:hi]}; }
    cp12: coverpoint v[12] { bins b[] = {[lo:hi]}; }
    cp13: coverpoint v[13] { bins b[] = {[lo:hi]}; }
    cp14: coverpoint v[14] { bins b[] = {[lo:hi]}; }
    cp15: coverpoint v[15] { bins b[] = {[lo:hi]}; }
    x: cross cp0, cp1, cp2, cp3, cp4, cp5, cp6, cp7,
             cp8, cp9, cp10, cp11, cp12, cp13, cp14, cp15 {
      bins all_one = binsof(cp0) intersect {1} &&
                     binsof(cp1) intersect {1} &&
                     binsof(cp2) intersect {1} &&
                     binsof(cp3) intersect {1} &&
                     binsof(cp4) intersect {1} &&
                     binsof(cp5) intersect {1} &&
                     binsof(cp6) intersect {1} &&
                     binsof(cp7) intersect {1} &&
                     binsof(cp8) intersect {1} &&
                     binsof(cp9) intersect {1} &&
                     binsof(cp10) intersect {1} &&
                     binsof(cp11) intersect {1} &&
                     binsof(cp12) intersect {1} &&
                     binsof(cp13) intersect {1} &&
                     binsof(cp14) intersect {1} &&
                     binsof(cp15) intersect {1};
      bins first01 = binsof(cp0) intersect {[0:1]};
      bins first0 = binsof(cp0) intersect {0};
      ignore_bins skip0 = binsof(cp0) intersect {0};
    }
  endgroup

  covergroup cg_small;
    option.per_instance = 1;
    cp: coverpoint s0 { bins b[] = {[0:1]}; }
    cq: coverpoint s1 { bins b[] = {[0:1]}; }
    x: cross cp, cq {
      bins low = binsof(cp) intersect {0};
      bins high = !binsof(cp) intersect {0};
      ignore_bins ig = binsof(cp) intersect {0} &&
                       binsof(cq) intersect {1};
    }
  endgroup

`ifdef ISSUE4255_2023
  int r0;
  bit r1;
  covergroup cg_ret(int lo, int hi);
    option.per_instance = 1;
    option.cross_retain_auto_bins = 0;
    cp: coverpoint r0 { bins b[] = {[lo:hi]}; }
    cq: coverpoint r1 { bins b[] = {[0:1]}; }
    x: cross cp, cq {
      bins chosen = binsof(cp) intersect {100};
    }
  endgroup
`endif

  task automatic check(string what, real got, real want);
    real tol = want * 1.0e-9;
    if (tol < 1.0e-12) tol = 1.0e-12;
    if (got < want - tol || got > want + tol) begin
      $display("FAILED %s = %.17g want %.17g", what, got, want);
      failures++;
    end
  endtask

  cg_big gb;
  cg_small gs;
`ifdef ISSUE4255_2023
  cg_ret gr;
`endif

  initial begin
    int i;
    gb = new(0, 2);
    for (i = 0; i < 16; i++) v[i] = 0;
    gb.sample();
    check("all-zero ignored", gb.x.get_inst_coverage(), 0.0);

    for (i = 0; i < 16; i++) v[i] = 1;
    gb.sample();
    check("all-one named", gb.x.get_inst_coverage(),
          200.0 / 14348909.0);
    check("all-one type named", gb.x.get_coverage(),
          200.0 / 14348909.0);

    for (i = 0; i < 16; i++) v[i] = 2;
    gb.sample();
    check("all-two automatic", gb.x.get_inst_coverage(),
          300.0 / 14348909.0);
    check("all-two type automatic", gb.x.get_coverage(),
          300.0 / 14348909.0);

    gs = new;
    s0 = 0; s1 = 0; gs.sample();
    check("small low", gs.x.get_inst_coverage(), 50.0);
    s0 = 0; s1 = 1; gs.sample();
    check("small ignored precedence", gs.x.get_inst_coverage(), 50.0);
    s0 = 1; s1 = 0; gs.sample();
    check("small complement", gs.x.get_inst_coverage(), 100.0);

`ifdef ISSUE4255_2023
    gr = new(0, 99999);
    r0 = 500; r1 = 0; gr.sample();
    check("retention auto not counted", gr.x.get_inst_coverage(), 0.0);
    r0 = 100; r1 = 1; gr.sample();
    check("retention named hit", gr.x.get_inst_coverage(), 100.0);
`endif

    if (failures == 0) $display("PASSED");
    else $display("FAILED %0d", failures);
  end
endmodule
