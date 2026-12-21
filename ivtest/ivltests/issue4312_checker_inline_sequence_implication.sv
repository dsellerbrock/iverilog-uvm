`timescale 1ns/1ns
// IEEE 1800-2017/2023 17.2, 17.3, 16.8.1, 16.12.7: a sequence actual in the
// antecedent of a static checker implication keeps its caller operands,
// delay and endpoint, and is cloned separately at each occurrence.
checker implication_chk(event clk, sequence s, input logic ok,
                        output int failures = 0, output time fail_time);
  c_imp: assert property (@clk s |-> ok)
    else begin failures += 1; fail_time = $time; end
endchecker

module issue4312_checker_inline_sequence_implication;
  bit clk = 0, a = 1, b = 1, ok = 1;
  sequence named_ab;
    @(posedge clk) a ##1 b;
  endsequence

  initial begin
    #5 clk = 1; #5 clk = 0;
    #5 clk = 1; #5 clk = 0;
    #5 clk = 1; #5 clk = 0;
  end

  int failures_i, failures_n, failures_c;
  time fail_time_i, fail_time_n, fail_time_c;
  implication_chk u_inline(posedge clk, a ##1 b, ok,
                           failures_i, fail_time_i);
  implication_chk u_named(posedge clk, named_ab, ok,
                          failures_n, fail_time_n);
  implication_chk u_clocked(posedge clk, @(posedge clk) a ##1 b, ok,
                            failures_c, fail_time_c);

  initial begin
    #12 ok = 0;
    #7 b = 0;
    #10;
    if (failures_i !== 1 || fail_time_i !== 15)
      $fatal(1, "inline implication failures=%0d at %0t",
             failures_i, fail_time_i);
    if (failures_n !== 1 || fail_time_n !== 15)
      $fatal(1, "named implication failures=%0d at %0t",
             failures_n, fail_time_n);
    if (failures_c !== 1 || fail_time_c !== 15)
      $fatal(1, "clocked implication failures=%0d at %0t",
             failures_c, fail_time_c);
    $display("implication ok inline=%0d/%0t named=%0d/%0t clocked=%0d/%0t",
             failures_i, fail_time_i, failures_n, fail_time_n,
             failures_c, fail_time_c);
    $finish(0);
  end
endmodule
