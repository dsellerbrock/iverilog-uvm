// IEEE 1800-2017 37.72 and 1800-2023 37.74: a source for loop exposes its
// body through VPI, and a declaring for scope returns that same body (issue
// #3884). Generated foreach and array-copy loops do not expose a source body.
`timescale 1ns/1ns
module top;
  int total = 0;
  int steps = 0;

  task omitted;
    int i;
    i = 0;
    for (; ; ) begin
      steps = steps + 1;
      i = i + 1;
      if (i == 3) break;
    end
  endtask

  task declaring;
    for (int i = 0; i < 3; i = i + 1) begin
      total = total + i;
      steps = steps + 1;
    end
  endtask

  task generated;
    int src[2];
    int dst[2];
    src[0] = 1;
    src[1] = 2;
    foreach (src[i])
      src[i] = src[i];
    dst = src;
    if (dst[0] != 1 || dst[1] != 2)
      $fatal(1, "generated loop copy mismatch");
  endtask

  initial begin
    omitted;
    if (steps != 3)
      $fatal(1, "omitted-header loop mismatch steps=%0d", steps);

    steps = 0;
    declaring;
    if (total != 3 || steps != 3)
      $fatal(1, "declaring loop mismatch total=%0d steps=%0d", total, steps);

    generated;
    $check_issue3884;
    $finish(0);
  end
endmodule
