`ifndef ISSUE3948_EDITION
`define ISSUE3948_EDITION "2017"
`endif

module issue3948_leaf #(parameter int CFG = 1);
  logic [1:0] data;
  logic flag [0:1];
endmodule

module issue3948_toggle_snapshot #(parameter int CFG = 1);
  localparam int ERROR = -1, NOCOV = 0, OK = 1;

  issue3948_leaf #(CFG) left();
  issue3948_leaf #(CFG) right();

  string path;
  string vpi_path;
  string corrupt_path;
  string missing_path;
  string bad_path;
  integer corrupt_fd;

  task automatic check(input bit ok, input string message);
    if (!ok) $fatal(1, "%s", message);
  endtask

  task automatic leaf_hits(input int wanted);
    check($coverage_get(`SV_COV_TOGGLE, `SV_COV_MODULE, left) === wanted,
          "leaf hits");
    check($coverage_get_max(`SV_COV_TOGGLE, `SV_COV_MODULE, left) === 4,
          "leaf max");
  endtask

  task automatic drive_left(input logic [1:0] data, input logic flag);
    left.data = data;
    left.flag[0] = flag;
    left.flag[1] = flag;
    #1;
  endtask

  initial begin
    path = {"work/issue3948_toggle_snapshot_", `ISSUE3948_EDITION};
    if ($value$plusargs("snapshot=%s", path)) begin end
    vpi_path = {path, ".vpi"};
    corrupt_path = {path, ".corrupt"};
    missing_path = {path, ".missing"};
    bad_path = {path, "/missing/file"};

    leaf_hits(0);

    if ($test$plusargs("save_only")) begin
      drive_left(2'b00, 1'b0);
      check($coverage_save(`SV_COV_TOGGLE, path) === OK, "save_only save");
      leaf_hits(0);
      $display("PASSED");
      $finish(0);
    end

    if ($test$plusargs("merge_only")) begin
      drive_left(2'b11, 1'b1);
      leaf_hits(0);
      check($coverage_merge(`SV_COV_TOGGLE, path) === OK, "merge_only merge");
      leaf_hits(4);
      $display("PASSED");
      $finish(0);
    end

    if ($test$plusargs("reject_only")) begin
      drive_left(2'b11, 1'b1);
      leaf_hits(0);
      check($coverage_merge(`SV_COV_TOGGLE, path) === ERROR,
            "reject_only different design accepted");
      leaf_hits(0);
      $display("PASSED");
      $finish(0);
    end

    if ($test$plusargs("save_error")) begin
      drive_left(2'b00, 1'b0);
      check($coverage_save(`SV_COV_TOGGLE, path) === ERROR,
            "save_error failed save reported success");
      leaf_hits(0);
      $display("PASSED");
      $finish(0);
    end

    // Observe only zero, then save. The snapshot must not change live masks.
    drive_left(2'b00, 1'b0);
    leaf_hits(0);
    check($coverage_save(`SV_COV_TOGGLE, path) === OK, "save zero snapshot");
    leaf_hits(0);

    // A matching snapshot without the requested type returns NOCOV.
    check($coverage_merge(`SV_COV_ASSERTION, path) === NOCOV,
          "toggle snapshot missing assertion type");

    // Reset, then observe only one on the same bits.
    check($coverage_control(`SV_COV_RESET, `SV_COV_TOGGLE, `SV_COV_HIER,
                            $root) === OK, "reset");
    drive_left(2'b11, 1'b1);
    leaf_hits(0);

    // Missing and corrupt inputs must fail without mutating live masks.
    check($coverage_merge(`SV_COV_TOGGLE, missing_path) === ERROR,
          "missing snapshot accepted");
    leaf_hits(0);
    corrupt_fd = $fopen(corrupt_path, "wb");
    check(corrupt_fd != 0, "could not create corrupt input");
    $fwrite(corrupt_fd, "not a coverage snapshot\n");
    $fclose(corrupt_fd);
    check($coverage_merge(`SV_COV_TOGGLE, corrupt_path) === ERROR,
          "corrupt snapshot accepted");
    leaf_hits(0);

    // An unavailable save fails without changing live masks.
    check($coverage_save(`SV_COV_TOGGLE, bad_path) === ERROR,
          "unavailable save reported success");
    leaf_hits(0);

    // Merge the zeros into the current ones: union gives both polarities.
    check($coverage_merge(`SV_COV_TOGGLE, path) === OK, "merge zero snapshot");
    leaf_hits(4);
    check($coverage_merge(`SV_COV_TOGGLE, path) === OK, "repeat merge");
    leaf_hits(4);
    check($coverage_get_max(`SV_COV_TOGGLE, `SV_COV_MODULE, right) === 4,
          "right max");
    check($coverage_get(`SV_COV_TOGGLE, `SV_COV_MODULE, right) === 0,
          "right instance mutated");

`ifdef ISSUE3948_VPI
    // Exercise a successful save and merge through VPI.
    check($coverage_control(`SV_COV_RESET, `SV_COV_TOGGLE, `SV_COV_HIER,
                            $root) === OK, "VPI reset");
    drive_left(2'b00, 1'b0);
    check($issue3948_vpi_save(vpi_path) === 0, "VPI save");
    leaf_hits(0);
    check($coverage_control(`SV_COV_RESET, `SV_COV_TOGGLE, `SV_COV_HIER,
                            $root) === OK, "VPI second reset");
    drive_left(2'b11, 1'b1);
    leaf_hits(0);
    check($issue3948_vpi_merge(missing_path) === -1, "VPI missing merge");
    check($issue3948_vpi_merge(vpi_path) === 0, "VPI merge");
    leaf_hits(4);
    check($coverage_get_max(`SV_COV_TOGGLE, `SV_COV_MODULE, right) === 4,
          "VPI right max");
`endif

    $display("PASSED");
    $finish(0);
  end
endmodule
