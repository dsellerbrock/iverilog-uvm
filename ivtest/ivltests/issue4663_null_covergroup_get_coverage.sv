// Issue #4663 (IEEE 1800-2017/2023 19.8): get_coverage() is a static
// method of a covergroup, coverpoint, or cross type. A null handle still
// selects the declared type and reports its merged type coverage.
module issue4663_null_covergroup_get_coverage;
  int v = 1;
  int w = 0;
  int covered, total;
  int failures = 0;
  real a, b, c, d;

  covergroup cg;
    cp: coverpoint v { bins x = {1}; bins y = {2}; }
  endgroup

  covergroup cg_cross;
    cp: coverpoint v { bins x = {1}; bins y = {2}; }
    cw: coverpoint w { bins p = {0}; bins q = {1}; }
    cx: cross cp, cw;
  endgroup

  task automatic check_real(string what, real got, real want);
    if (got < want - 1.0e-9 || got > want + 1.0e-9) begin
      $display("FAILED %s = %0.6f, want %0.6f", what, got, want);
      failures += 1;
    end
  endtask

  task automatic check_int(string what, int got, int want);
    if (got != want) begin
      $display("FAILED %s = %0d, want %0d", what, got, want);
      failures += 1;
    end
  endtask

  cg h, live;
  cg_cross hx, live_x;

  initial begin
    live = new;
    live.sample();
    live_x = new;
    live_x.sample();

    a = cg::get_coverage();
    b = live.get_coverage();
    c = h.get_coverage();
    covered = -1; total = -1;
    d = h.get_coverage(covered, total);
    check_real("type scope group", a, 50.0);
    check_real("live handle group", b, 50.0);
    check_real("null handle group", c, 50.0);
    check_real("null handle group with counts", d, 50.0);
    check_int("null handle group covered", covered, 1);
    check_int("null handle group total", total, 2);

    check_real("null handle coverpoint", h.cp.get_coverage(), 50.0);
    covered = -1; total = -1;
    check_real("null handle coverpoint with counts",
               h.cp.get_coverage(covered, total), 50.0);
    check_int("null handle coverpoint covered", covered, 1);
    check_int("null handle coverpoint total", total, 2);

    check_real("null handle cross", hx.cx.get_coverage(), 25.0);
    covered = -1; total = -1;
    check_real("null handle cross with counts",
               hx.cx.get_coverage(covered, total), 25.0);
    check_int("null handle cross covered", covered, 1);
    check_int("null handle cross total", total, 4);

    if (failures == 0) $display("PASSED");
  end
endmodule
