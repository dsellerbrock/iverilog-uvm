// IEEE 1800-2017/2023 19.3, 19.5, 19.5.1.1 and 19.5.7: a fixed value-bin
// array over a constructor-dependent range evaluates a run-time 'with'
// filter at construction time. Filter-first arrays publish only retained
// occurrences; distribute-first arrays keep the unfiltered distribution and
// a keep set. Signed ranges, embedded instance constants and later changes
// to constructor actuals preserve the constructed per-instance bins.
module issue4254_constructor_filter_bin_array;
  covergroup ff(int unsigned hi) with function sample(int unsigned v);
    option.per_instance = 1;
    cp: coverpoint v {
      bins f[2] = {[0:hi]} with (item % 3 == 0);
    }
  endgroup

  covergroup df(int unsigned hi) with function sample(int unsigned v);
    option.per_instance = 1;
    type_option.distribute_first = 1;
    cp: coverpoint v {
      bins f[2] = {[0:hi]} with (item % 3 == 0);
    }
  endgroup

  covergroup sf(int signed lo, int signed hi) with function sample(int signed v);
    option.per_instance = 1;
    cp: coverpoint v {
      bins f[2] = {[lo:hi]} with (item % 2 == 0);
    }
  endgroup

  class emb;
    const int unsigned hi;
    covergroup cg with function sample(int unsigned v);
      option.per_instance = 1;
      cp: coverpoint v {
        bins f[2] = {[0:hi]} with (item % 3 == 0);
      }
    endgroup
    function new(int unsigned h);
      hi = h;
      cg = new;
    endfunction
  endclass

  ff ff_a, ff_b, ff_c;
  df df_a, df_b, df_c;
  sf sf_cg;
  emb e_a, e_b, e_keep;
  int unsigned actual;
  int errors = 0;

  task automatic expect_cov(input real got, input real want,
                            input string what);
    if (got < want - 0.000001 || got > want + 0.000001) begin
      $display("FAILED %s: got %0.6f want %0.6f", what, got, want);
      errors += 1;
    end
  endtask

  initial begin
    // Filter-first: hi=9000 puts 6000 in the second bin (3001 passers,
    // 1500 in bin 0); hi=18000 puts it in the first (3000 in bin 0).
    ff_a = new(9000);
    ff_a.sample(0);
    expect_cov(ff_a.cp.get_inst_coverage(), 50.0, "ff hi=9000 first");
    ff_a.sample(6000);
    expect_cov(ff_a.cp.get_inst_coverage(), 100.0, "ff hi=9000 second");

    ff_b = new(18000);
    ff_b.sample(0);
    ff_b.sample(6000);
    expect_cov(ff_b.cp.get_inst_coverage(), 50.0, "ff hi=18000 shares bin");

    // hi=9001 distinguishes retain-before-distribute from distribute-first:
    // filter-first puts 4500 in bin 1, while distribute-first keeps it in
    // raw bin 0.
    ff_c = new(9001);
    ff_c.sample(1);
    expect_cov(ff_c.cp.get_inst_coverage(), 0.0, "ff rejects 1");
    ff_c.sample(0);
    expect_cov(ff_c.cp.get_inst_coverage(), 50.0, "ff bin 0");
    ff_c.sample(4500);
    expect_cov(ff_c.cp.get_inst_coverage(), 100.0, "ff 4500 in bin 1");

    // Distribute-first: the raw distribution decides the bin; rejected
    // values hit no bin and an emptied bin disappears.
    df_a = new(9000);
    df_a.sample(1);
    expect_cov(df_a.cp.get_inst_coverage(), 0.0, "df rejects 1");
    df_a.sample(0);
    df_a.sample(6000);
    expect_cov(df_a.cp.get_inst_coverage(), 100.0, "df hi=9000 two raw bins");

    df_b = new(18000);
    df_b.sample(0);
    df_b.sample(6000);
    expect_cov(df_b.cp.get_inst_coverage(), 50.0, "df hi=18000 raw bin 0");
    df_b.sample(9000);
    expect_cov(df_b.cp.get_inst_coverage(), 100.0, "df hi=18000 raw bin 1");

    df_c = new(9001);
    df_c.sample(0);
    expect_cov(df_c.cp.get_inst_coverage(), 50.0, "df hi=9001 bin 0");
    df_c.sample(4500);
    expect_cov(df_c.cp.get_inst_coverage(), 50.0, "df 4500 in raw bin 0");
    df_c.sample(9000);
    expect_cov(df_c.cp.get_inst_coverage(), 100.0, "df 9000 in raw bin 1");

    // Signed zero-crossing range: -4,-2 in bin 0 and 0,2,4 in bin 1.
    sf_cg = new(-4, 5);
    sf_cg.sample(-4);
    expect_cov(sf_cg.cp.get_inst_coverage(), 50.0, "sf negative bin 0");
    sf_cg.sample(1);
    expect_cov(sf_cg.cp.get_inst_coverage(), 50.0, "sf rejects odd");
    sf_cg.sample(4);
    expect_cov(sf_cg.cp.get_inst_coverage(), 100.0, "sf positive bin 1");

    // Embedded class instance constant: ranges defer until the parent link
    // exists, then freeze before new returns.
    e_a = new(9000);
    e_a.cg.sample(0);
    e_a.cg.sample(6000);
    expect_cov(e_a.cg.cp.get_inst_coverage(), 100.0, "embedded hi=9000");
    e_b = new(18000);
    e_b.cg.sample(0);
    e_b.cg.sample(6000);
    expect_cov(e_b.cg.cp.get_inst_coverage(), 50.0, "embedded hi=18000");

    actual = 9000;
    e_keep = new(actual);
    actual = 18000;
    e_keep.cg.sample(0);
    e_keep.cg.sample(6000);
    expect_cov(e_keep.cg.cp.get_inst_coverage(), 100.0,
               "constructor actual change leaves bins intact");

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED count=%0d", errors);
    $finish;
  end
endmodule
