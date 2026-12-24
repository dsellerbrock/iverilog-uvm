class real_containers;
  rand real da[];
  rand real q[$];
  rand shortreal sa[];
  rand shortreal sq[$];

  function new();
    da = new[3];
    da = '{0.0, 0.0, 0.0};
    q = {0.0, 0.0};
    sa = new[2];
    sa = '{0.0, 0.0};
    sq = {0.0, 0.0};
  endfunction
endclass

module test;
  real_containers a, b;
  bit saw_positive, saw_negative;

  initial begin
    a = new;
    b = new;
    a.srandom(3536);
    b.srandom(3536);
    repeat (8) begin
      if (!a.randomize() || !b.randomize())
        $fatal(1, "Unconstrained container randomize failed");
      if (a.da.size() != 3 || a.q.size() != 2
          || a.sa.size() != 2 || a.sq.size() != 2)
        $fatal(1, "Randomization changed a container size");
      foreach (a.da[i]) begin
        if ($realtobits(a.da[i]) !== $realtobits(b.da[i]))
          $fatal(1, "Replay diverged for dynamic array element %0d", i);
        if ((($realtobits(a.da[i]) >> 52) & 64'h7ff) == 64'h7ff)
          $fatal(1, "Nonfinite dynamic array draw at %0d", i);
        if (a.da[i] > 1.0e306) saw_positive = 1;
        if (a.da[i] < -1.0e306) saw_negative = 1;
      end
      foreach (a.q[i])
        if ($realtobits(a.q[i]) !== $realtobits(b.q[i]))
          $fatal(1, "Replay diverged for queue element %0d", i);
      foreach (a.sa[i])
        if ($realtobits(a.sa[i]) !== $realtobits(b.sa[i]))
          $fatal(1, "Replay diverged for shortreal dynamic array element %0d", i);
      foreach (a.sq[i])
        if ($realtobits(a.sq[i]) !== $realtobits(b.sq[i]))
          $fatal(1, "Replay diverged for shortreal queue element %0d", i);
    end
    if (!saw_positive || !saw_negative)
      $fatal(1, "Missing large positive or negative real draws");

    a.da[1] = 0.25;
    a.da[1].rand_mode(0);
    a.q[1] = -0.5;
    a.q[1].rand_mode(0);
    if (!a.randomize() || a.da[1] != 0.25 || a.q[1] != -0.5)
      $fatal(1, "Disabled real container element changed");
    $display("PASSED");
  end
endmodule
