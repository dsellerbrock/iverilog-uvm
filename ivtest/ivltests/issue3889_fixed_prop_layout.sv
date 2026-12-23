// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p of a class fixed-array
// property whose leaf is an associative array must render each map with its
// declared key and value types. The read temporary keeps the fixed dimensions
// and the parsed associative layout without changing the stored slots.
class issue3889_holder;
  int m[2][string];
  int sm[2][int];
  int unsigned um[2][int unsigned];
  int desc[1:-1][int];
endclass

module issue3889_fixed_prop_layout;
  task automatic check(input string got, input string want);
    if (got != want) begin
      $display("FAIL got=%s want=%s", got, want);
      $fatal(1, "issue3889 format mismatch");
    end
  endtask

  initial begin
    automatic issue3889_holder h = new;
    automatic issue3889_holder nilh = null;

    h.m[1]["k"] = 9;
    h.sm[1][-1] = -1;
    h.um[1][32'hffffffff] = 32'hffffffff;
    h.desc[1][-1] = 11;
    h.desc[-1][-2] = 22;

    $display("m=%p", h.m);
    $display("m1=%p m0=%p", h.m[1], h.m[0]);
    $display("sm=%p sm1=%p sm0=%p", h.sm, h.sm[1], h.sm[0]);
    $display("um=%p um1=%p", h.um, h.um[1]);
    $display("desc=%p", h.desc);
    $display("nil=%p", nilh);

    check($sformatf("%p", h.m), "'{'{}, '{k:9}}");
    check($sformatf("%p", h.m[1]), "'{k:9}");
    check($sformatf("%p", h.m[0]), "'{}");
    check($sformatf("%p", h.sm), "'{'{default:'0}, '{-1:-1}}");
    check($sformatf("%p", h.sm[1]), "'{-1:-1}");
    check($sformatf("%p", h.sm[0]), "'{default:'0}");
    check($sformatf("%p", h.um),
          "'{'{default:'0}, '{4294967295:4294967295}}");
    check($sformatf("%p", h.um[1]), "'{4294967295:4294967295}");
    check($sformatf("%p", h.desc),
          "'{'{-1:11}, '{default:'0}, '{-2:22}}");
    check($sformatf("%p", nilh), "null");

    if (h.m[1]["k"] != 9 || h.m[0].size() != 0) $fatal(1, "m read");
    if (h.sm[1][-1] != -1 || h.sm[0].size() != 0) $fatal(1, "sm read");
    if (h.um[1][32'hffffffff] != 32'hffffffff
        || h.um[0].size() != 0) $fatal(1, "um read");
    if (h.desc[1][-1] != 11 || h.desc[-1][-2] != 22
        || h.desc[0].size() != 0) $fatal(1, "desc read");
    $display("PASSED");
  end
endmodule
