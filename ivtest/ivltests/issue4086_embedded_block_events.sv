class C;
  int value;
  covergroup cg @@(begin run or end run);
    cp: coverpoint value { bins zero = {0}; bins one = {1}; }
  endgroup
  function new(); cg = new; endfunction
  task run(); value = 1; endtask
endclass

class G;
  int value;
  int en;
  covergroup cg @@(begin run or end run);
    cp: coverpoint value iff (en == 1) {
      bins zero = {0}; bins one = {1};
    }
  endgroup
  function new(int e); en = e; cg = new; endfunction
  task run(); value = 1; endtask
endclass

class M;
  int value;
  covergroup cg @@(begin run or end run);
    cp: coverpoint value { bins zero = {0}; bins one = {1}; }
  endgroup
  function new(); endfunction
  task run(); value = 1; endtask
endclass

class R;
  int value;
  covergroup cg @@(begin run or end run);
    cp: coverpoint value { bins zero = {0}; bins one = {1}; }
  endgroup
  function new(); cg = new; endfunction
  task run(int mode);
    value = 1;
    if (mode == 1) return;
    if (mode == 2) disable run;
  endtask
endclass

class B;
  int value;
  covergroup cg @@(begin run or end run);
    cp: coverpoint value { bins zero = {0}; bins one = {1}; }
  endgroup
  function new(); cg = new; endfunction
  virtual task run(); value = 1; endtask
endclass

class E extends B;
endclass

class D extends B;
  task run(); value = 7; super.run(); endtask
endclass

class S;
  static int value;
  covergroup cg @@(begin run or end run);
    cp: coverpoint value { bins zero = {0}; bins one = {1}; }
  endgroup
  function new(); cg = new; endfunction
  static task run(); value = 1; endtask
endclass

module issue4086_embedded_block_events;
  C c1, c2;
  G g1, g2, g3;
  M m1;
  R r1, r2, r3;
  E e1;
  D d1;
  B h;
  S s1, s2, s4;

  initial begin
    c1 = new; c2 = new;
    c1.run();
    if (c1.cg.get_inst_coverage() != 100.0)
      $fatal(1, "c1 coverage %0.1f, expected 100", c1.cg.get_inst_coverage());
    if (c2.cg.get_inst_coverage() != 0.0)
      $fatal(1, "unselected c2 coverage %0.1f, expected 0", c2.cg.get_inst_coverage());

    g1 = new(1); g2 = new(1); g3 = new(0);
    g1.run();
    g3.run();
    if (g1.cg.get_inst_coverage() != 100.0)
      $fatal(1, "g1 coverage %0.1f, expected 100", g1.cg.get_inst_coverage());
    if (g2.cg.get_inst_coverage() != 0.0)
      $fatal(1, "unselected g2 coverage %0.1f, expected 0", g2.cg.get_inst_coverage());
    if (g3.cg.get_inst_coverage() != 0.0)
      $fatal(1, "guarded g3 coverage %0.1f, expected 0", g3.cg.get_inst_coverage());

    m1 = new;
    m1.run();
    if (m1.value != 1)
      $fatal(1, "method with no constructed group did not run");

    r1 = new; r2 = new; r3 = new;
    r1.run(0);
    r2.run(1);
    r3.run(2);
    if (r1.cg.get_inst_coverage() != 100.0)
      $fatal(1, "normal task coverage %0.1f, expected 100", r1.cg.get_inst_coverage());
    if (r2.cg.get_inst_coverage() != 100.0)
      $fatal(1, "returning task coverage %0.1f, expected 100", r2.cg.get_inst_coverage());
    if (r3.cg.get_inst_coverage() != 50.0)
      $fatal(1, "disabled task coverage %0.1f, expected 50", r3.cg.get_inst_coverage());

    e1 = new;
    h = e1;
    h.run();
    if (e1.cg.get_inst_coverage() != 100.0)
      $fatal(1, "inherited base-handle coverage %0.1f, expected 100", e1.cg.get_inst_coverage());

    d1 = new;
    h = d1;
    h.run();
    if (d1.cg.get_inst_coverage() != 100.0)
      $fatal(1, "overridden base-handle coverage %0.1f, expected 100", d1.cg.get_inst_coverage());

    s1 = new; s2 = new;
    S::run();
    if (s1.cg.get_inst_coverage() != 100.0 || s2.cg.get_inst_coverage() != 100.0)
      $fatal(1, "static target coverage %0.1f/%0.1f, expected 100/100",
             s1.cg.get_inst_coverage(), s2.cg.get_inst_coverage());

    $display("PASSED");
    $display("issue 4086 embedded block events");
    $finish(0);
  end
endmodule
