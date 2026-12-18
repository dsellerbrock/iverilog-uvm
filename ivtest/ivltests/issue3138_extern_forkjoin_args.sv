// IEEE 1800-2017/2023 25.7.4: an extern forkjoin task may declare formal
// arguments. A call runs every connected provider task with the call's
// arguments and joins them; the last provider to finish writes its outputs.
interface issue3138_bus;
  int got = 0;
  extern forkjoin task job(input int d, output int who);
  modport t(ref got, export job);
  initial begin
    int w;
    #1 job(3, w);
    $display("J %0d %0t", w, $time);
  end
endinterface

module issue3138_mem #(parameter int ID = 0) (issue3138_bus.t a);
  task a.job(input int d, output int who);
    #(d + ID) who = ID;
  endtask
endmodule

module issue3138_extern_forkjoin_args;
  issue3138_bus i();
  issue3138_mem #(1) m1(i.t);
  issue3138_mem #(2) m2(i.t);
endmodule
