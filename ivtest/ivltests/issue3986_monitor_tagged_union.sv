/*
 * IEEE 1800-2017/2023 21.2.3: when a monitored variable changes value,
 * the whole argument list is displayed again at the end of the time
 * step. A whole unpacked tagged-union variable changes on a tag update
 * and on an active-member update, and does not change on an equal
 * assignment.
 */
`timescale 1ns/1ns
module top;
  typedef union tagged {
    int Number;
    void Empty;
    struct { int A; int B; } Pair;
    real Real;
  } first_t;

  first_t f;

  initial begin
    f = tagged Number (7);
    $monitor("t=%0t mon %p", $time, f);
    #1 f = tagged Number (7);              // equal assignment: no display
    #1 f = tagged Number (8);
    #1 begin
	 f = tagged Empty;                 // change and reversion in one
	 f = tagged Number (8);            // time slot: one display
       end
    #1 f = tagged Empty;
    #1 f = tagged Pair ('{A: 9, B: 10});
    #1 f.Pair.A = 11;                      // active-member update
    #1 f = tagged Real (1.0);
    #1 f = tagged Real (1.0 + 2.0**-40);   // distinct value, same %p text
    #1 $monitor("t=%0t repl %p", $time, f); // replacement monitor
    #1 $monitoroff;
    #1 f = tagged Empty;                   // suppressed while monitor is off
    #1 $monitoron;
    #1 f = tagged Number (3);
    #1 $monitor("t=%0t third %p", $time, f);
    #1 f = tagged Number (4);
    #1 $finish;
  end
endmodule
