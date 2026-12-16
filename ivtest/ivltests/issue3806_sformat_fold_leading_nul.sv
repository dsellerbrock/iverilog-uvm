// IEEE 1800-2017/2023 21.2.1.7: compile-time folding of $sformatf must
// strip leading NUL bytes before applying field width (issue #3806).
module issue3806_sformat_fold_leading_nul;
  localparam string FOLDED = $sformatf("[%4s]", "\0ab");
  initial begin
    $display("FOLDED=%s", FOLDED);
  end
endmodule