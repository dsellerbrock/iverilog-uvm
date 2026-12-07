// Compatibility control for the historical Verilog literal field width.
module issue3806_s_format_leading_nul_2005;
  localparam P = "";
  reg [127:0] result;

  initial begin
    $sformat(result, "[%s][%s][%0s][%s]", "", "\000ab", "", P);
    if (result === "[ ][ ab][][ ]")
      $display("PASS");
    else
      $display("FAIL: unexpected Verilog-2005 result '%0s'", result);
  end
endmodule
