module issue3411_wildcard_fixed_bins;
  logic [3:0] value;

  covergroup cg;
    cp: coverpoint value {
      wildcard bins w[2] = {4'b11??};
    }
  endgroup

  cg cov = new;

  initial begin
    value = 4'bxxxx;
    cov.sample();
    if (cov.get_inst_coverage() != 0.0)
      $fatal(1, "wildcard bin array matched an X sample");

    value = 12;
    cov.sample();
    if (cov.get_inst_coverage() != 50.0)
      $fatal(1, "first matched value did not hit the first bin");

    value = 13;
    cov.sample();
    if (cov.get_inst_coverage() != 50.0)
      $fatal(1, "second matched value did not stay in the first bin");

    value = 14;
    cov.sample();
    if (cov.get_inst_coverage() != 100.0)
      $fatal(1, "third matched value did not hit the second bin");

    value = 15;
    cov.sample();
    if (cov.get_inst_coverage() != 100.0)
      $fatal(1, "fourth matched value did not stay in the second bin");

    $display("wildcard_fixed_bins_coverage=%0.1f", cov.get_inst_coverage());
    $display("PASSED");
  end
endmodule
