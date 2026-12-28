// Issue #4247: merged sparse cross bins are the exact union of the
// automatic bin regions published by each instance, with dense names
// inside the union counted once and dense names outside counted once.
module issue4247_sparse_cross_union;
  int failures = 0;
  int u;
  bit w;

  covergroup cg_union(int lo, int hi);
    type_option.merge_instances = 1;
    cp: coverpoint u { bins big[] = {[lo:hi]}; }
    cq: coverpoint w;
    x: cross cp, cq {
      ignore_bins ig = binsof(cp) intersect {[50000:60000]};
    }
  endgroup

  covergroup cg_thresh(int lo, int hi);
    type_option.merge_instances = 1;
    cp: coverpoint u { bins big[] = {[lo:hi]}; }
    cq: coverpoint w;
    x: cross cp, cq { option.at_least = 2; }
  endgroup

  covergroup cg_exempt(int cut, int use_queue);
    type_option.merge_instances = 1;
    cp: coverpoint u { bins big[] = {[0:99999]}; }
    cq: coverpoint w;
    x: cross cp, cq {
      function CrossQueueType cut_pairs(int c);
        if (c >= 0) cut_pairs.push_back(CrossValType'('{c, 0}));
        if (c >= 0) cut_pairs.push_back(CrossValType'('{c, 1}));
      endfunction
      function CrossQueueType q(int n);
        if (n > 0) q.push_back(CrossValType'('{5, 0}));
      endfunction
      ignore_bins ig = cut_pairs(cut);
      bins s = q(use_queue);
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

  cg_union ua, ub, ua2, uc, ud;
  cg_thresh ta, tb;
  cg_exempt ea, eb, ec;

  initial begin
    ua = new(0, 99999);
    u = 3; w = 0; ua.sample();
    check("first sparse instance", ua.x.get_coverage(), 100.0 / 179998.0);

    ub = new(200000, 299999);
    check("disjoint sparse instance", ua.x.get_coverage(), 100.0 / 379998.0);

    ua2 = new(0, 99999);
    check("overlapping sparse instance", ua.x.get_coverage(), 100.0 / 379998.0);

    uc = new(0, 9);
    check("dense inside union", ua.x.get_coverage(), 100.0 / 379998.0);

    ud = new(400000, 400009);
    check("unsampled dense outside", ua.x.get_coverage(), 100.0 / 380018.0);

    u = 250000; w = 1; ub.sample();
    check("two distinct names", ua.x.get_coverage(), 200.0 / 380018.0);

    ua = null;
    check("retired sparse instance", ub.x.get_coverage(), 200.0 / 380018.0);

    ta = new(100000, 199999);
    tb = new(100000, 199999);
    u = 100005; w = 0; ta.sample();
    check("sparse threshold first hit", ta.x.get_coverage(), 0.0);
    u = 100005; w = 0; tb.sample();
    check("sparse threshold shared name", ta.x.get_coverage(),
          100.0 / 200000.0);

    ea = new(5, 0);
    eb = new(6, 0);
    ec = new(7, 1);
    u = 5; w = 0; ea.sample();
    check("ignored in one instance", eb.x.get_coverage(), 0.0);
    u = 6; w = 0; eb.sample();
    check("ignored value in other", eb.x.get_coverage(), 0.0);
    u = 5; w = 0; eb.sample();
    check("automatic name kept by other", eb.x.get_coverage(),
          100.0 / 200001.0);
    u = 5; w = 0; ec.sample();
    check("named set bin plus automatic", eb.x.get_coverage(),
          200.0 / 200001.0);

    if (failures == 0) $display("PASSED");
    else $display("FAILED %0d", failures);
  end
endmodule
