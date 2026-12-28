// IEEE 1800-2017/2023 19.5.1, 19.5.1.1, 19.5.5 and 19.7.1: a distribute-first
// fixed value-bin array keeps its unfiltered distribution, evaluates a
// non-range 'with' filter, and leaves only bins that contain a kept value.
module issue4253_distribute_first_filter_bin_array;
  covergroup cg_fixed with function sample(int unsigned v);
    option.per_instance = 1;
    type_option.distribute_first = 1;
    cp: coverpoint v {
      bins f[70000] = {[0:139999]} with (item % 3 == 0);
    }
  endgroup

  covergroup cg_not with function sample(int unsigned v);
    option.per_instance = 1;
    type_option.distribute_first = 1;
    cp: coverpoint v {
      bins g[70000] = {[0:139999]} with (item % 3 != 0);
    }
  endgroup

  covergroup cg_carve with function sample(int unsigned v);
    option.per_instance = 1;
    type_option.distribute_first = 1;
    cp: coverpoint v {
      bins f[70000] = {[0:139999]} with (item % 3 == 0);
      ignore_bins zero = {0};
    }
  endgroup

  covergroup cg_chunk with function sample(int unsigned v);
    option.per_instance = 1;
    type_option.distribute_first = 1;
    cp: coverpoint v {
      bins one[1] = {[0:200000]} with (item % 3 == 0);
    }
  endgroup

  cg_fixed fixed_cg;
  cg_not not_cg;
  cg_carve carve_cg;
  cg_chunk chunk_cg;
  int errors = 0;

  task automatic expect_cov(input real got, input real want, input string what);
    if (got < want - 0.000001 || got > want + 0.000001) begin
      $display("FAILED %s: got %0.6f want %0.6f", what, got, want);
      errors += 1;
    end
  endtask

  initial begin
    fixed_cg = new;
    fixed_cg.sample(0);
    fixed_cg.sample(3);
    fixed_cg.sample(4);
    expect_cov(fixed_cg.cp.get_inst_coverage(), 200.0 / 46667.0,
               "fixed distribute-first passers");

    not_cg = new;
    not_cg.sample(4);
    not_cg.sample(5);
    expect_cov(not_cg.cp.get_inst_coverage(), 100.0 / 70000.0,
               "two accepted values share an original bin");
    not_cg.sample(139997);
    not_cg.sample(139999);
    expect_cov(not_cg.cp.get_inst_coverage(), 300.0 / 70000.0,
               "last raw bins stay live");

    carve_cg = new;
    carve_cg.sample(0);
    carve_cg.sample(3);
    carve_cg.sample(6);
    expect_cov(carve_cg.cp.get_inst_coverage(), 200.0 / 46666.0,
               "ignored kept value empties no additional bin");

    chunk_cg = new;
    chunk_cg.sample(1);
    expect_cov(chunk_cg.cp.get_inst_coverage(), 0.0, "single-bin rejected value");
    chunk_cg.sample(0);
    expect_cov(chunk_cg.cp.get_inst_coverage(), 100.0, "single-bin accepted value");
    chunk_cg.sample(3);
    expect_cov(chunk_cg.cp.get_inst_coverage(), 100.0, "single-bin repeated hit");

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED count=%0d", errors);
    $finish;
  end
endmodule
