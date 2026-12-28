interface issue3860_if;
  logic s;
endinterface

class issue3860_class;
  bit p;
  function automatic int m(input int v);
    return v != 0;
  endfunction
endclass

module top;
  issue3860_class obj, obj2;
  virtual issue3860_if vif;
  issue3860_if i1();
  issue3860_if i2();
  int x, calls;
  event ev;

  function automatic int pred(input int v);
    calls = calls + 1;
    return v != 0;
  endfunction

  task automatic wait_member;
    wait (obj.p);
  endtask

  task automatic wait_vif;
    wait (vif.s);
  endtask

  task automatic wait_ev;
    wait (ev.triggered);
  endtask

  task automatic wait_call;
    wait (pred(x));
  endtask

  task automatic wait_method;
    wait (obj.m(x));
  endtask

  task automatic wait_constant_call;
    wait (pred(0));
  endtask

  task automatic wait_arg(input int v);
    wait (pred(v));
  endtask

  initial begin
    obj = new;
    obj2 = new;
    vif = i1;
    obj.p = 0;
    obj2.p = 0;
    i1.s = 0;
    i2.s = 1;
    x = 0;
    calls = 0;

    $issue3860_check_before;

    fork
      wait_member();
      wait_vif();
      wait_ev();
      wait_call();
      wait_method();
      wait_constant_call();
    join_none

    #1;
    obj.p = 1;
    $issue3860_check_phase1;

    #1;
    obj = obj2;
    $issue3860_check_phase2;

    #1;
    vif = i2;
    $issue3860_check_phase3;

    #1;
    ->ev;
    $issue3860_check_phase4;

    #1;
    x = 1;
    $issue3860_check_phase5;

    #1;
    fork
      wait_arg(0);
      wait_arg(1);
    join_none

    #2;
    $issue3860_check_auto;
    if (calls < 1)
      $fatal(1, "predicate side effect missing");

    $display("PASSED");
    $finish;
  end
endmodule
