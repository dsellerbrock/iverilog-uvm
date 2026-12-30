// Issue #4246: CrossQueueType set bins on sparse crosses.  Distinct value
// tuples resolve through live symbolic choices, duplicate queue entries
// count once, matches N and matches $ follow the resolved tuples, and
// ignore/illegal routing keeps the automatic total exact.
module issue4246_sparse_cross_set;
  int failures = 0;
  int v, nv;
  bit w;

  covergroup cg_set(int n);
    option.per_instance = 1;
    cp: coverpoint v { bins big[] = {[0:99999]}; }
    cq: coverpoint w;
    x: cross cp, cq {
      function CrossQueueType pair(int count);
        pair.push_back(CrossValType'('{5, 0}));
        if (count > 1)
          pair.push_back(CrossValType'('{7, 1}));
      endfunction
      bins s = pair(n);
    }
  endgroup

  covergroup cg_overlap(int mode);
    option.per_instance = 1;
    cp: coverpoint v { bins f[100000] = {[0:199999]}; }
    cq: coverpoint w;
    x: cross cp, cq {
      function CrossQueueType two_pairs(int n);
        if (n >= 0) two_pairs.push_back(CrossValType'('{0, 0}));
        if (n >= 0) two_pairs.push_back(CrossValType'('{1, 0}));
        if (n >= 0) two_pairs.push_back(CrossValType'('{2, 0}));
        if (n >= 0) two_pairs.push_back(CrossValType'('{3, 0}));
      endfunction
      bins s = two_pairs(mode) matches 2;
    }
  endgroup

  covergroup cg_dup(int mode);
    option.per_instance = 1;
    cp: coverpoint v { bins f[100000] = {[0:199999]}; }
    cq: coverpoint w;
    x: cross cp, cq {
      function CrossQueueType dup_pairs(int n);
        if (n >= 0) dup_pairs.push_back(CrossValType'('{0, 0}));
        if (n >= 0) dup_pairs.push_back(CrossValType'('{0, 0}));
        if (n >= 0) dup_pairs.push_back(CrossValType'('{2, 0}));
        if (n >= 0) dup_pairs.push_back(CrossValType'('{2, 0}));
      endfunction
      bins s = dup_pairs(mode) matches 2;
    }
  endgroup

  covergroup cg_all(int mode);
    option.per_instance = 1;
    cp: coverpoint v { bins f[100000] = {[0:199999]}; }
    cq: coverpoint w;
    x: cross cp, cq {
      function CrossQueueType all_values(int n);
        if (n >= 0) all_values.push_back(CrossValType'('{0, 0}));
        if (n >= 0) all_values.push_back(CrossValType'('{1, 0}));
        if (n >= 0) all_values.push_back(CrossValType'('{2, 0}));
        if (n >= 0) all_values.push_back(CrossValType'('{3, 0}));
      endfunction
      bins s = all_values(mode) matches $;
    }
  endgroup

  covergroup cg_all_partial(int mode);
    option.per_instance = 1;
    cp: coverpoint v { bins f[100000] = {[0:199999]}; }
    cq: coverpoint w;
    x: cross cp, cq {
      function CrossQueueType partial_values(int n);
        if (n >= 0) partial_values.push_back(CrossValType'('{0, 0}));
        if (n >= 0) partial_values.push_back(CrossValType'('{2, 0}));
        if (n >= 0) partial_values.push_back(CrossValType'('{3, 0}));
      endfunction
      bins s = partial_values(mode) matches $;
    }
  endgroup

  covergroup cg_all_carve(int mode);
    option.per_instance = 1;
    cp: coverpoint v { bins f[100000] = {[0:199999]};
                       ignore_bins cut = {1}; }
    cq: coverpoint w;
    x: cross cp, cq {
      function CrossQueueType carve_values(int n);
        if (n >= 0) carve_values.push_back(CrossValType'('{0, 0}));
        if (n >= 0) carve_values.push_back(CrossValType'('{2, 0}));
        if (n >= 0) carve_values.push_back(CrossValType'('{3, 0}));
      endfunction
      bins s = carve_values(mode) matches $;
    }
  endgroup

  covergroup cg_routing(int n);
    option.per_instance = 1;
    cp: coverpoint v { bins big[] = {[0:99999]}; }
    cq: coverpoint w;
    x: cross cp, cq {
      function CrossQueueType normal_set(int count);
        if (count >= 0) normal_set.push_back(CrossValType'('{5, 0}));
        if (count > 1)
          normal_set.push_back(CrossValType'('{7, 1}));
      endfunction
      function CrossQueueType ignored_one(int count);
        if (count >= 0) ignored_one.push_back(CrossValType'('{9, 1}));
      endfunction
      function CrossQueueType illegal_one(int count);
        if (count >= 0) illegal_one.push_back(CrossValType'('{11, 0}));
      endfunction
      function CrossQueueType lost_witness(int count);
        if (count >= 0) lost_witness.push_back(CrossValType'('{30, 1}));
      endfunction
      bins s = normal_set(n);
      ignore_bins ig = ignored_one(n);
      illegal_bins bad = illegal_one(n);
      bins lost = lost_witness(n);
      ignore_bins kill_lost = lost_witness(n);
    }
  endgroup

  task automatic check(string what, real got, real want);
    real tol = want * 1.0e-9;
    if (tol < 1.0e-12) tol = 1.0e-12;
    if (got < want - tol || got > want + tol) begin
      $display("FAILED %s = %.17g want %.17g", what, got, want);
      failures++;
    end
  endtask

  cg_set gs;
  cg_overlap go;
  cg_dup gd;
  cg_all ga;
  cg_all_partial gap;
  cg_all_carve gac;
  cg_routing gr;
  initial begin
    gs = new(2);
    go = new(1);
    gd = new(1);
    ga = new(1);
    gap = new(1);
    gac = new(1);
    gr = new(2);

    v = 5; w = 0; gs.sample();
    v = 9; w = 1; gs.sample();
    check("set", gs.x.get_inst_coverage(), 100.0 * 2.0 / 199999.0);

    v = 0; w = 0; go.sample();
    v = 2; w = 0; go.sample();
    check("overlap matches 2", go.x.get_inst_coverage(),
          100.0 / 199999.0);

    v = 0; w = 0; gd.sample();
    v = 2; w = 0; gd.sample();
    check("duplicate", gd.x.get_inst_coverage(), 100.0 * 2.0 / 200000.0);

    v = 0; w = 0; ga.sample();
    v = 2; w = 0; ga.sample();
    check("matches all", ga.x.get_inst_coverage(), 100.0 / 199999.0);

    v = 0; w = 0; gap.sample();
    v = 2; w = 0; gap.sample();
    check("matches all partial", gap.x.get_inst_coverage(),
          100.0 * 2.0 / 200000.0);

    v = 0; w = 0; gac.sample();
    v = 2; w = 0; gac.sample();
    check("matches all carved", gac.x.get_inst_coverage(),
          100.0 / 199999.0);

    v = 20; w = 0; gr.sample();
    check("routing auto", gr.x.get_inst_coverage(), 100.0 / 199996.0);
    v = 9; w = 1; gr.sample();
    check("routing ignored", gr.x.get_inst_coverage(), 100.0 / 199996.0);
    v = 30; w = 1; gr.sample();
    check("routing lost", gr.x.get_inst_coverage(), 100.0 / 199996.0);
    v = 5; w = 0; gr.sample();
    check("routing named", gr.x.get_inst_coverage(), 200.0 / 199996.0);

    if (failures == 0) $display("PASSED");
    else $display("FAILED %0d", failures);
  end
endmodule
