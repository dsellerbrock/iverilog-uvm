// IEEE 1800-2017/2023 19.5.1, 19.5.4, 19.5.5 and 19.5.7: a fixed-size
// wildcard bin array distributes pattern occurrences in declaration order and
// numeric order, retaining duplicates across patterns, then applies carving.
module issue4250_wildcard_fixed_occurrence;
  logic [3:0] base_v, carve_v;
  logic [3:0] over_v, iff_v;
  logic gate;
  logic signed [3:0] signed_v;
  logic [3:0] cross_v;
  bit flag_v;
  logic [63:0] wide_v;
  logic [3:0] ff_v, df_v;
  int errors = 0;

  covergroup cg_base;
    option.per_instance = 1;
    cp: coverpoint base_v {
      wildcard bins w[4] = {4'b1?1?, 4'b0?0?, 4'b1110};
    }
  endgroup

  covergroup cg_iff;
    option.per_instance = 1;
    cp: coverpoint iff_v {
      wildcard bins w[2] = {4'b1?1?} iff (gate);
    }
  endgroup

  covergroup cg_over;
    option.per_instance = 1;
    cp: coverpoint over_v {
      wildcard bins w[8] = {4'b11??};
    }
  endgroup

  covergroup cg_signed;
    option.per_instance = 1;
    cp: coverpoint signed_v {
      wildcard bins w[2] = {4'sb1?1?, 4'sb0?0?};
    }
  endgroup

  covergroup cg_signed_all;
    option.per_instance = 1;
    cp: coverpoint signed_v {
      wildcard bins w[3] = {4'sb????};
    }
  endgroup

  covergroup cg_carve;
    option.per_instance = 1;
    cp: coverpoint carve_v {
      wildcard bins w[4] = {4'b1?1?, 4'b0?0?, 4'b1110};
      ignore_bins skip = {[0:1]};
    }
  endgroup

  covergroup cg_cross;
    option.per_instance = 1;
    cp: coverpoint cross_v {
      wildcard bins w[4] = {4'b1?1?, 4'b0?0?, 4'b1110};
    }
    cf: coverpoint flag_v {
      bins one = {1};
    }
    cx: cross cp, cf {
      bins chosen = binsof(cp.w) intersect {4'd14} &&
                    binsof(cf.one);
    }
  endgroup

  covergroup cg_wide;
    option.per_instance = 1;
    cp: coverpoint wide_v {
      wildcard bins all[3] = {64'h????????????????};
    }
  endgroup

  covergroup cg_filter_first;
    option.per_instance = 1;
    cp: coverpoint ff_v {
      wildcard bins w[3] = {4'b0?0?} with (item == 4 || item == 5);
    }
  endgroup

  covergroup cg_distribute_first;
    option.per_instance = 1;
    type_option.distribute_first = 1;
    cp: coverpoint df_v {
      wildcard bins w[3] = {4'b0?0?} with (item == 4 || item == 5);
    }
  endgroup

  task automatic check(input real got, input real want, input string what);
    if (got < want - 0.0001 || got > want + 0.0001) begin
      $display("FAILED %s: got %0.4f want %0.4f", what, got, want);
      errors += 1;
    end
  endtask

  cg_base cov_base = new;
  cg_iff cov_iff = new;
  cg_over cov_over = new;
  cg_signed cov_signed = new;
  cg_signed_all cov_signed_all = new;
  cg_carve cov_carve = new;
  cg_cross cov_cross = new;
  cg_wide cov_wide = new;
  cg_filter_first cov_filter_first = new;
  cg_distribute_first cov_distribute_first = new;

  initial begin
    base_v = 4'd14;
    cov_base.sample();
    check(cov_base.cp.get_inst_coverage(), 50.0,
          "duplicate occurrence crosses two bins");
    base_v = 4'd10;
    cov_base.sample();
    check(cov_base.cp.get_inst_coverage(), 75.0,
          "value 10 hits the first bin");
    base_v = 4'd11;
    cov_base.sample();
    check(cov_base.cp.get_inst_coverage(), 75.0,
          "value 11 shares the first bin");
    base_v = 4'bxxxx;
    cov_base.sample();
    check(cov_base.cp.get_inst_coverage(), 75.0, "X sample hits no bin");

    iff_v = 4'd10;
    gate = 1'b0;
    cov_iff.sample();
    check(cov_iff.cp.get_inst_coverage(), 0.0, "false iff guard");
    gate = 1'bx;
    cov_iff.sample();
    check(cov_iff.cp.get_inst_coverage(), 0.0, "X iff guard");
    gate = 1'b1;
    cov_iff.sample();
    check(cov_iff.cp.get_inst_coverage(), 50.0, "true iff guard");

    over_v = 4'd7;
    cov_over.sample();
    check(cov_over.cp.get_inst_coverage(), 0.0, "outside pattern");
    over_v = 4'd12;
    cov_over.sample();
    check(cov_over.cp.get_inst_coverage(), 25.0, "oversized N first value");
    over_v = 4'd13;
    cov_over.sample();
    check(cov_over.cp.get_inst_coverage(), 50.0, "oversized N second value");
    over_v = 4'd14;
    cov_over.sample();
    check(cov_over.cp.get_inst_coverage(), 75.0, "oversized N third value");
    over_v = 4'd15;
    cov_over.sample();
    check(cov_over.cp.get_inst_coverage(), 100.0, "oversized N fourth value");

    signed_v = -4'sd6;
    cov_signed.sample();
    check(cov_signed.cp.get_inst_coverage(), 50.0, "signed negative bin");
    signed_v = 4'sd0;
    cov_signed.sample();
    check(cov_signed.cp.get_inst_coverage(), 100.0, "signed nonnegative bin");

    signed_v = 4'sd2;
    cov_signed_all.sample();
    check(cov_signed_all.cp.get_inst_coverage(), 100.0 / 3.0,
          "signed order first sample");
    signed_v = 4'sd7;
    cov_signed_all.sample();
    check(cov_signed_all.cp.get_inst_coverage(), 100.0 / 3.0,
          "signed order shares the last bin");
    signed_v = -4'sd8;
    cov_signed_all.sample();
    check(cov_signed_all.cp.get_inst_coverage(), 200.0 / 3.0,
          "signed negative first bin");

    carve_v = 4'd0;
    cov_carve.sample();
    check(cov_carve.cp.get_inst_coverage(), 0.0, "carved value hits nothing");
    carve_v = 4'd14;
    cov_carve.sample();
    check(cov_carve.cp.get_inst_coverage(), 200.0 / 3.0,
          "carved empty bin is dropped from denominator");
    carve_v = 4'd10;
    cov_carve.sample();
    check(cov_carve.cp.get_inst_coverage(), 100.0, "surviving bins");

    cross_v = 4'd4;
    flag_v = 1'b1;
    cov_cross.sample();
    check(cov_cross.cx.get_inst_coverage(), 100.0 / 3.0,
          "intersect selects the whole wildcard bin");
    cross_v = 4'd14;
    cov_cross.sample();
    check(cov_cross.cx.get_inst_coverage(), 100.0 / 3.0,
          "whole wildcard bin keeps one selected cross bin");

    wide_v = 64'h5555555555555554;
    cov_wide.sample();
    check(cov_wide.cp.get_inst_coverage(), 100.0 / 3.0,
          "wide bin 0 boundary");
    wide_v = 64'h5555555555555555;
    cov_wide.sample();
    check(cov_wide.cp.get_inst_coverage(), 200.0 / 3.0,
          "wide bin 1 boundary");
    wide_v = 64'haaaaaaaaaaaaaaaa;
    cov_wide.sample();
    check(cov_wide.cp.get_inst_coverage(), 100.0, "wide bin 2 boundary");
    wide_v = 64'hffffffffffffffff;
    cov_wide.sample();
    check(cov_wide.cp.get_inst_coverage(), 100.0, "wide last value");
    wide_v = 64'haaaaaaaaaaaaaaa9;
    cov_wide.sample();
    check(cov_wide.cp.get_inst_coverage(), 100.0, "wide bin 1 interior");

    ff_v = 4'd4;
    cov_filter_first.sample();
    check(cov_filter_first.cp.get_inst_coverage(), 50.0,
          "filter-first partitions kept occurrences");
    ff_v = 4'd5;
    cov_filter_first.sample();
    check(cov_filter_first.cp.get_inst_coverage(), 100.0,
          "filter-first second kept occurrence");

    df_v = 4'd4;
    cov_distribute_first.sample();
    check(cov_distribute_first.cp.get_inst_coverage(), 100.0,
          "distribute-first keeps surviving raw bin");
    df_v = 4'd5;
    cov_distribute_first.sample();
    check(cov_distribute_first.cp.get_inst_coverage(), 100.0,
          "distribute-first keeps both values in one bin");

    if (errors == 0)
      $display("PASSED");
    else
      $fatal(1, "FAILED %0d checks", errors);
    $finish;
  end
endmodule
