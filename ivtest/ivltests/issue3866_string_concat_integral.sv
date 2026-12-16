// IEEE 1800-2017/2023 11.4.12.2: when a concatenation has a string
// operand, all other operands are implicitly converted to string.
module t;
  logic [47:0] f;
  logic [15:0] h;
  string s, t;
  initial begin
    f = "v=%0d!"; h = "hi"; t = "T-";
    s = {t, "-", f};
    $display("r1 [%s] %0d", s, s.len());
    s = {t, h};
    $display("r2 [%s] %0d", s, s.len());
    $display("r3 [%s]", {t, f});
    if ({t, h} == "T-hi") $display("r4 eq");
    $display("PASSED");
  end
endmodule
