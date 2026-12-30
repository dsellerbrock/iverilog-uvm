class real_queue_state;
  real q[$];
  int pos = 1;
  bit guard = 0;
  function new();
    q = '{4.5, 5.75};
  endfunction
  constraint checks {
    q[0] == 4.5;
    q[pos] == 5.75;
    foreach (q[i]) q[i] > 4.0 && q[i] < 10.0;
    if (guard) q[5] == 1.0;
  }
endclass

class real_array_state;
  real da[];
  int pos = 1;
  bit guard = 0;
  function new();
    da = new[2];
    da = '{1.5, 2.25};
  endfunction
  constraint checks {
    da[0] == 1.5;
    da[pos] == 2.25;
    foreach (da[i]) da[i] > 1.0 && da[i] < 10.0;
    if (guard) da[5] == 1.0;
  }
endclass

module test;
  real_queue_state rq;
  real_array_state ra;
  initial begin
    rq = new;
    ra = new;
    $display("queue legal=%0d", rq.randomize(null));
    rq.q[1] = 6.5;
    $display("queue changed=%0d", rq.randomize(null));
    rq.q[1] = 5.75;
    rq.pos = 0;
    $display("queue pos=%0d", rq.randomize(null));
    rq.pos = 1;
    rq.guard = 1;
    $display("queue absent=%0d", rq.randomize(null));

    $display("array legal=%0d", ra.randomize(null));
    ra.da[1] = 3.25;
    $display("array changed=%0d", ra.randomize(null));
    ra.da[1] = 2.25;
    ra.pos = 0;
    $display("array pos=%0d", ra.randomize(null));
    ra.pos = 1;
    ra.guard = 1;
    $display("array absent=%0d", ra.randomize(null));
  end
endmodule
