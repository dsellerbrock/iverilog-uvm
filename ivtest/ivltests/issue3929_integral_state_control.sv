class int_queue_state;
  int q[$];
  int pos = 1;
  bit guard = 0;
  function new();
    q = '{7, 9};
  endfunction
  constraint checks {
    q[0] == 7;
    q[pos] == 9;
    foreach (q[i]) q[i] > 0;
    if (guard) q[5] == 3;
  }
endclass

class int_array_state;
  int da[];
  int pos = 1;
  bit guard = 0;
  function new();
    da = new[2];
    da = '{11, 13};
  endfunction
  constraint checks {
    da[0] == 11;
    da[pos] == 13;
    foreach (da[i]) da[i] > 0;
    if (guard) da[5] == 3;
  }
endclass

module test;
  int_queue_state iq;
  int_array_state ia;
  initial begin
    iq = new;
    ia = new;
    $display("queue legal=%0d", iq.randomize(null));
    iq.q[1] = 10;
    $display("queue changed=%0d", iq.randomize(null));
    iq.q[1] = 9;
    iq.pos = 0;
    $display("queue pos=%0d", iq.randomize(null));
    iq.pos = 1;
    iq.guard = 1;
    $display("queue absent=%0d", iq.randomize(null));

    $display("array legal=%0d", ia.randomize(null));
    ia.da[1] = 14;
    $display("array changed=%0d", ia.randomize(null));
    ia.da[1] = 13;
    ia.pos = 0;
    $display("array pos=%0d", ia.randomize(null));
    ia.pos = 1;
    ia.guard = 1;
    $display("array absent=%0d", ia.randomize(null));
  end
endmodule
