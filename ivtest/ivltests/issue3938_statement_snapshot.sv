// IEEE 1800-2017/2023 40.3.2.4-40.3.2.5: statement coverage snapshots.
module issue3938_dut(input bit clk, input bit sel);
  int x;
  always @(posedge clk) begin
    if (sel) x = 1;
    else x = 2;
  end
endmodule

module issue3938_no_data;
  bit x;
  initial begin
    x = #1 !x;  // unsupported statement keeps this owner without coverage data
    if ($coverage_save(`SV_COV_STATEMENT, "work/issue3938_no_data.db") !== 0)
      $fatal(1, "save without statement data did not return NOCOV");
    if ($coverage_merge(`SV_COV_STATEMENT, "work/issue3938_no_data.db") !== -1)
      $fatal(1, "merge missing snapshot did not return ERROR");
    $display("PASSED");
    $finish(0);
  end
endmodule

module issue3938_statement_snapshot #(parameter int CFG = 1);
  localparam int ERROR = -1, NOCOV = 0, OK = 1;
  bit clk = 0;
  bit sel = 0;
  issue3938_dut dut(clk, sel);
  string path;
  string missing_path;
  string corrupt_path;
  string bad_path;
  integer corrupt_fd;

  task automatic check(input bit ok, input string message);
    if (!ok) $fatal(1, "%s", message);
  endtask

  task automatic tick(input bit s);
    sel = s;
    clk = 0;
    #1;
    clk = 1;
    #1;
    clk = 0;
    #1;
  endtask

  task automatic dut_hits(input int wanted);
    check($coverage_get(`SV_COV_STATEMENT, `SV_COV_MODULE, dut) === wanted,
          "dut hits");
    check($coverage_get_max(`SV_COV_STATEMENT, `SV_COV_MODULE, dut) === 5,
          "dut max");
  endtask

  initial begin
    path = "work/issue3938_statement_snapshot.db";
    if ($value$plusargs("snapshot=%s", path)) begin end
    missing_path = {path, ".missing"};
    corrupt_path = {path, ".corrupt"};
    bad_path = {path, "/missing/file"};
    dut_hits(1);

    if ($test$plusargs("save_only")) begin
      tick(1);
      dut_hits(4);
      check($coverage_save(`SV_COV_STATEMENT, path) === OK, "save_only save");
      dut_hits(4);
      $display("PASSED");
      $finish(0);
    end

    if ($test$plusargs("merge_only")) begin
      tick(0);
      dut_hits(4);
      check($coverage_merge(`SV_COV_STATEMENT, path) === OK,
            "merge_only merge");
      dut_hits(5);
      $display("PASSED");
      $finish(0);
    end

    if ($test$plusargs("reject_only")) begin
      tick(0);
      dut_hits(4);
      check($coverage_merge(`SV_COV_STATEMENT, path) === ERROR,
            "reject_only different design accepted");
      dut_hits(4);
      $display("PASSED");
      $finish(0);
    end

    if ($test$plusargs("save_error")) begin
      tick(1);
      dut_hits(4);
      check($coverage_save(`SV_COV_STATEMENT, path) === ERROR,
            "save_error failed save reported success");
      dut_hits(4);
      $display("PASSED");
      $finish(0);
    end

    tick(1);
    dut_hits(4);
    check($coverage_save(`SV_COV_STATEMENT, path) === OK,
          "save partial snapshot");
    dut_hits(4);

    check($coverage_merge(`SV_COV_TOGGLE, path) === NOCOV,
          "statement snapshot missing toggle type");

    check($coverage_control(`SV_COV_RESET, `SV_COV_STATEMENT, `SV_COV_HIER,
                            $root) === OK, "reset");
    dut_hits(0);
    tick(0);
    dut_hits(4);

    check($coverage_merge(`SV_COV_STATEMENT, missing_path) === ERROR,
          "missing snapshot accepted");
    dut_hits(4);
    corrupt_fd = $fopen(corrupt_path, "wb");
    check(corrupt_fd != 0, "could not create corrupt input");
    $fwrite(corrupt_fd, "not a coverage snapshot\n");
    $fclose(corrupt_fd);
    check($coverage_merge(`SV_COV_STATEMENT, corrupt_path) === ERROR,
          "corrupt snapshot accepted");
    dut_hits(4);
    check($coverage_save(`SV_COV_STATEMENT, bad_path) === ERROR,
          "unavailable save reported success");
    dut_hits(4);

    check($coverage_merge(`SV_COV_STATEMENT, path) === OK,
          "merge partial snapshot");
    dut_hits(5);
    check($coverage_merge(`SV_COV_STATEMENT, path) === OK, "repeat merge");
    dut_hits(5);

    $display("PASSED");
    $finish(0);
  end
endmodule
