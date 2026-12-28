// IEEE 1800-2017/2023 19.5.1.1: a non-range 'with' filter over a large
// fixed-size value bin array keeps every passing candidate value and
// coalesces adjacent passers into compact value ranges.
module issue4252_filter_first_bin_array;
  covergroup cg_fixed with function sample(int unsigned v);
    option.per_instance = 1;
    cp: coverpoint v {
      bins f[70000] = {[0:209999]} with (item % 3 == 0);
    }
  endgroup

  covergroup cg_dense with function sample(int unsigned v);
    option.per_instance = 1;
    cp: coverpoint v {
      bins dense[1001] = {[0:2000]} with (item >= 1000);
    }
  endgroup

  covergroup cg_signed with function sample(int v);
    option.per_instance = 1;
    cp: coverpoint v {
      bins even[] = {[-20:20]} with (item % 2 == 0);
    }
  endgroup

  cg_fixed fixed_cg;
  cg_dense dense_cg;
  cg_signed signed_cg;
  int errors = 0;

  task automatic expect_cov(input real got, input real want, input string what);
    if (got < want - 0.0001 || got > want + 0.0001) begin
      $display("FAILED %s: got %0.6f want %0.6f", what, got, want);
      errors += 1;
    end
  endtask

  initial begin
    fixed_cg = new;
    fixed_cg.sample(0);
    expect_cov(fixed_cg.cp.get_inst_coverage(), 100.0 / 70000.0, "fixed first passer");
    fixed_cg.sample(1);
    expect_cov(fixed_cg.cp.get_inst_coverage(), 100.0 / 70000.0, "fixed rejected value");
    fixed_cg.sample(209997);
    expect_cov(fixed_cg.cp.get_inst_coverage(), 200.0 / 70000.0, "fixed last passer");

    dense_cg = new;
    dense_cg.sample(999);
    expect_cov(dense_cg.cp.get_inst_coverage(), 0.0, "dense rejected value");
    dense_cg.sample(1000);
    expect_cov(dense_cg.cp.get_inst_coverage(), 100.0 / 1001.0, "dense first passer");
    dense_cg.sample(2000);
    expect_cov(dense_cg.cp.get_inst_coverage(), 200.0 / 1001.0, "dense last passer");

    signed_cg = new;
    signed_cg.sample(-21);
    expect_cov(signed_cg.cp.get_inst_coverage(), 0.0, "signed rejected value");
    signed_cg.sample(-20);
    expect_cov(signed_cg.cp.get_inst_coverage(), 100.0 / 21.0, "signed first passer");

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED count=%0d", errors);
    $finish;
  end
endmodule
