`timescale 1ns/1ns
// IEEE 1800-2017/2023 17.2, 17.3, 16.8.1: a named inline sequence actual
// carries its own caller clock and caller delay bound, even when the checker
// declares locals with the same names. The operand update in the clock slot
// must be sampled in the Preponed region.
checker named_monitor(sequence s, output int hits = 0, failures = 0,
                      output time hit_time, fail_time);
  int clk_named = 0, a = 0, b = 0;
  localparam int D = 1;
  named_check: assert property (s)
    begin hits += 1; hit_time = $time; end
    else begin failures += 1; fail_time = $time; end
endchecker

module issue4311_inline_sequence_port_m(input logic x, y, output logic z);
  assign z = x & y;
endmodule

module issue4311_checker_inline_sequence_named;
  bit clk_named = 0, a = 1, b = 1;
  localparam int D = 2;

  initial begin
    #3;
    forever #4 clk_named = ~clk_named;
  end

  int hits, failures;
  time hit_time, fail_time;
  named_monitor u(.s(@(posedge clk_named) a ##D b),
                  .hits(hits), .failures(failures),
                  .hit_time(hit_time), .fail_time(fail_time));

  logic x = 1, y = 1, z;
  issue4311_inline_sequence_port_m port_control(.x((x)), .y(((y))), .z(z));

  initial begin
    @(posedge clk_named);
    a = 0;  // Same clock slot: the Preponed sample at 7 still sees 1.
    #17;
    if (z !== 1'b1)
      $fatal(1, "ordinary parenthesized port control gave z=%b", z);
    if (hits !== 1 || hit_time !== 23 || failures !== 2 || fail_time !== 23)
      $fatal(1, "hits=%0d at %0t failures=%0d at %0t",
             hits, hit_time, failures, fail_time);
    $display("named done");
    $finish(0);
  end
endmodule
