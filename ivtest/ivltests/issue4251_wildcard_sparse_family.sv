// IEEE 1800-2017/2023 19.5.1, 19.5.4, 19.5.5: a fixed wildcard bin array
// larger than the dense counter limit is represented by ordered sparse
// wildcard segments. Matching values map to occurrence ordinals, carving and
// cross selector overlap stay interval arithmetic, and the original bin
// indexes remain visible to coverage queries.
module issue4251_wildcard_sparse_family;
  logic [17:0] v18;
  logic [25:0] huge_v;
  logic flag_v;
  int errors = 0;

  covergroup cg_basic;
    option.per_instance = 1;
    cp: coverpoint v18 {
      wildcard bins w[70000] = {18'b?????????????????0, 18'd4};
      ignore_bins skip = {[0:1]};
    }
  endgroup

  covergroup cg_cross;
    option.per_instance = 1;
    cp: coverpoint v18 {
      wildcard bins w[70000] = {18'b?????????????????0};
      ignore_bins skip = {[0:1], [140000:140000]};
    }
    cf: coverpoint flag_v {
      bins one = {1};
    }
    cx: cross cp, cf {
      bins live_value = binsof(cp.w) intersect {140002} &&
                        binsof(cf.one);
      ignore_bins other_cp = !binsof(cp.w) intersect {140002};
    }
  endgroup

  covergroup cg_carved_selector;
    option.per_instance = 1;
    cp: coverpoint v18 {
      wildcard bins w[70000] = {18'b?????????????????0};
      ignore_bins skip = {[0:1], [140000:140000]};
    }
    cf: coverpoint flag_v {
      bins one = {1};
    }
    cx: cross cp, cf {
      bins carved_value = binsof(cp.w) intersect {140000} &&
                          binsof(cf.one);
      ignore_bins other_cp = !binsof(cp.w) intersect {140000};
    }
  endgroup

  covergroup cg_huge;
    option.per_instance = 1;
    cp: coverpoint huge_v {
      wildcard bins w[17000000] = {26'b?????????????????????????0};
    }
    cf: coverpoint flag_v {
      bins one = {1};
    }
    cx: cross cp, cf {
      bins chosen = binsof(cp.w) intersect {26'd4} &&
                    binsof(cf.one);
      ignore_bins other_cp = !binsof(cp.w) intersect {26'd4};
    }
  endgroup

  task automatic check(input real got, input real want, input string what);
    if (got < want - 0.0001 || got > want + 0.0001) begin
      $display("FAILED %s: got %0.4f want %0.4f", what, got, want);
      errors += 1;
    end
  endtask

  cg_basic cov_basic = new;
  cg_cross cov_cross = new;
  cg_carved_selector cov_carved = new;
  cg_huge cov_huge = new;

  initial begin
    v18 = 18'd4;
    cov_basic.sample();
    check(cov_basic.cp.get_inst_coverage(), 100.0 * 2 / 69999,
          "value 4 hits logical bins 2 and 69999");
    check(cg_basic::cp::get_coverage(), 100.0 * 2 / 69999,
          "type coverage uses the same sparse family");
    check(cg_basic::get_coverage(), 100.0 * 2 / 69999,
          "group type coverage uses the same sparse family");

    v18 = 18'd5;
    cov_basic.sample();
    check(cov_basic.cp.get_inst_coverage(), 100.0 * 2 / 69999,
          "odd value hits no bin");
    v18 = 18'bx;
    cov_basic.sample();
    check(cov_basic.cp.get_inst_coverage(), 100.0 * 2 / 69999,
          "X sample hits no bin");
    v18 = 18'd140000;
    cov_basic.sample();
    check(cov_basic.cp.get_inst_coverage(), 100.0 * 2 / 69999,
          "another remainder-bin value leaves coverage unchanged");

    flag_v = 1'b1;
    v18 = 18'd140002;
    cov_cross.sample();
    cov_carved.sample();
    check(cov_cross.cx.get_inst_coverage(), 100.0,
          "live remainder value is selected");
    check(cov_carved.cx.get_inst_coverage(), 0.0,
          "selector does not claim a partly carved bin through a carved value");
    v18 = 18'd140000;
    cov_cross.sample();
    cov_carved.sample();
    check(cov_cross.cx.get_inst_coverage(), 100.0,
          "ignored carved value does not sample the cross");
    check(cov_carved.cx.get_inst_coverage(), 0.0,
          "ignored carved value leaves the carved selector empty");

    huge_v = 26'd4;
    cov_huge.sample();
    check(cov_huge.cp.get_inst_coverage(), 100.0 / 17000000.0,
          "large family narrow intersect hits bin 2");
    check(cov_huge.cx.get_inst_coverage(), 100.0,
          "large family sparse cross plans by intervals");

    if (errors == 0)
      $display("PASSED");
    else
      $fatal(1, "FAILED %0d checks", errors);
    $finish;
  end
endmodule
