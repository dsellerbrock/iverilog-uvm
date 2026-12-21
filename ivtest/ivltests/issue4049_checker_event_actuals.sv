// IEEE 1800-2017/2023 17.2, 17.3, 16.12.18 and 9.4.2.1: checker event
// formals accept an event expression, including plain, grouped, guarded and
// mixed named-event or signal lists. An event-only always_ff wakes once per
// qualifying occurrence, including coincident leaves.
int wake_count[0:4];
bit [63:0] wake_mask[0:4];

checker evck(event ev, input int id);
  always_ff @(ev) begin
    wake_count[id] <= wake_count[id] + 1;
    wake_mask[id] <= wake_mask[id] | (64'd1 << $time);
  end
endchecker

module issue4049_checker_event_actuals;
  logic a = 0, b = 0, c = 0, guard = 1;
  event ev;

  evck ordered(a or b, 0);
  evck named(.ev((a or b) or c), .id(1));
  evck guarded(a iff guard, 2);
  evck mixed(ev or c, 3);
  evck explicit(posedge a or c, 4);

  initial begin
    for (int i = 0; i < 5; i++) begin
      wake_count[i] = 0;
      wake_mask[i] = 0;
    end
    #5 a = 1;
    #5 begin b = 1; c = 1; end
    #5 a = 0;
    #5 guard = 0;
    #5 a = 1;
    #5 guard = 1;
    #5 a = 0;
    #5 ->ev;
    #5 begin ->ev; c = 0; end
    #5 begin a = 1; b = 0; c = 1; end
    #1;
    if (wake_count[0] !== 6 ||
        wake_mask[0] !== ((64'd1 << 5) | (64'd1 << 10) | (64'd1 << 15) |
                          (64'd1 << 25) | (64'd1 << 35) | (64'd1 << 50)))
      $fatal(1, "ordered a or b: count=%0d mask=%h",
             wake_count[0], wake_mask[0]);
    if (wake_count[1] !== 7 ||
        wake_mask[1] !== ((64'd1 << 5) | (64'd1 << 10) | (64'd1 << 15) |
                          (64'd1 << 25) | (64'd1 << 35) | (64'd1 << 45) |
                          (64'd1 << 50)))
      $fatal(1, "named grouped: count=%0d mask=%h",
             wake_count[1], wake_mask[1]);
    if (wake_count[2] !== 4 ||
        wake_mask[2] !== ((64'd1 << 5) | (64'd1 << 15) | (64'd1 << 35) |
                          (64'd1 << 50)))
      $fatal(1, "guarded leaf: count=%0d mask=%h",
             wake_count[2], wake_mask[2]);
    if (wake_count[3] !== 4 ||
        wake_mask[3] !== ((64'd1 << 10) | (64'd1 << 40) | (64'd1 << 45) |
                          (64'd1 << 50)))
      $fatal(1, "mixed named-event and signal: count=%0d mask=%h",
             wake_count[3], wake_mask[3]);
    if (wake_count[4] !== 5 ||
        wake_mask[4] !== ((64'd1 << 5) | (64'd1 << 10) | (64'd1 << 25) |
                          (64'd1 << 45) | (64'd1 << 50)))
      $fatal(1, "explicit edge list: count=%0d mask=%h",
             wake_count[4], wake_mask[4]);
    $display("PASSED");
  end
endmodule
