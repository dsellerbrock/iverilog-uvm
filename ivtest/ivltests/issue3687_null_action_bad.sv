// A null statement cannot be the optional pass statement before an
// assertion's else (IEEE 1800-2017/2023 16.3 Syntax 16-1, Annex A.6.3).

module issue3687_null_action_bad;
  initial begin
    assert (1'b0); else $display("assertion fail action");
  end
endmodule
