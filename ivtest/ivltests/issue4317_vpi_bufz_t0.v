// Issue #4317 (part 1 of #3502): VPI view of the time-zero driver of
// an undelayed explicit continuous assignment from a packed two-state
// variable. The C module issue4317_vpi_bufz_t0.c checks the
// cbStartOfSimulation view (staged, delivered state reads Z), a source
// write made from a start-of-simulation callback, a weak-strength
// assignment driver, and a resolved net whose driver changes while
// the net itself does not.
module top;
  // T0: default strengths. A cbStartOfSimulation callback writes b=1
  // while the staged preload delivery is still pending; the write is
  // staged, not delivered inside the callback window.
  bit b;
  tri t;
  assign t = b;

  // T1: weak strengths. The assignment driver must still read Z until
  // its one time-zero delivery (38.36.1, 38.36.3).
  bit w;
  tri tw;
  assign (weak0, weak1) tw = w;

  // T2: resolved case. d drives 1->0 at t=1 through a weak driver
  // while a strong constant holds r at 1, so only the driver's own
  // callback sees the change.
  bit d = 1'b1;
  tri r;
  assign (weak0, weak1) r = d;
  assign r = 1'b1;

  initial begin
    #1 d = 1'b0;
    #1 $vpibt0done;
  end
endmodule
