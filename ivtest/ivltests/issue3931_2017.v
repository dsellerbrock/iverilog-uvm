class integral_containers_2017;
  rand int da[];
  rand int q[$];

  function new();
    da = new[3];
    q = new[2];
    foreach (da[i]) da[i] = 0;
    foreach (q[i]) q[i] = 0;
  endfunction

  constraint ranges {
    foreach (da[i]) da[i] inside {[i : i + 2], [-(i + 2) : -(i + 1)]};
    foreach (q[i]) q[i] == (i * 2 + 1);
  }
endclass

module test;
  integral_containers_2017 a, b;
  integer i;

  initial begin
    a = new;
    b = new;
    a.srandom(3931);
    b.srandom(3931);
    repeat (16) begin
      if (!a.randomize() || !b.randomize())
        $fatal(1, "Integral container solve failed");
      if (a.da.size() != 3 || a.q.size() != 2
          || b.da.size() != 3 || b.q.size() != 2)
        $fatal(1, "Randomization changed an integral container size");
      for (i = 0; i < 3; i++) begin
        if (a.da[i] !== b.da[i])
          $fatal(1, "Integral replay diverged for da[%0d]", i);
        if (!((a.da[i] >= i && a.da[i] <= i + 2)
              || (a.da[i] >= -(i + 2) && a.da[i] <= -(i + 1))))
          $fatal(1, "da[%0d] outside its ranges (%0d)", i, a.da[i]);
      end
      for (i = 0; i < 2; i++) begin
        if (a.q[i] !== b.q[i] || a.q[i] != i * 2 + 1)
          $fatal(1, "Integral queue element %0d wrong", i);
      end
    end
    $display("PASSED");
  end
endmodule
