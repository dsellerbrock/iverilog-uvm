// Issue #4417: a general-purpose `always @(e.triggered)` is an ordinary
// event control and must not be rejected as an always process without a
// delay (IEEE 1800-2017/2023 9.2.2.1, 9.4.2, 15.5.3). The compiler lowers
// the wait to a generated system task, which used to report NO_DELAY.

`define CHECK(cond, what) \
  if (!(cond)) begin errors++; $display("FAILED %s", what); end

module t;
  event e;
  int ordinary = 0;
  int transitions = 0;
  int errors = 0;

  always @(e) ordinary++;
  always @(e.triggered) transitions++;

  initial begin
    #1 -> e;
    #1 -> e;
    #1;
    `CHECK(ordinary == 2, "ordinary count");
    `CHECK(transitions == 1, "triggered transition count");
    if (errors != 0) $fatal(1, "FAILED: %0d checks", errors);
    $display("PASSED");
  end
endmodule
