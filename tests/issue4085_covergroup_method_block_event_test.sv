// IEEE 1800-2017/2023 19.3 (Syntax 19-1), 8.10, 8.23: a covergroup
// block event may name a static class method qualified by its class,
// e.g. `covergroup cg @(begin C::m or end C::m);`. The events bind to
// the method without any object handle.
module issue4085_covergroup_method_block_event_test;
  int mode = 0;
  int r;
  int errors = 0;

  class C;
    static function int f_m(int x);
      f_m = x;
    endfunction

    static task t_m();
      mode = 1;
    endtask

    static function int f_r(int x);
      mode = 7;
      return x;
    endfunction

    static task t_ret();
      mode = 2;
      return;
    endtask
  endclass

  class D;
    static function int f_m(int x);
      return 0;
    endfunction

    static task t_m();
      mode = 9;
    endtask
  endclass

  covergroup cg_task @@(begin C::t_m or end C::t_m);
    cp: coverpoint mode { bins zero = {0}; bins one = {1}; }
  endgroup

  covergroup cg_func @@(end C::f_m);
    cp: coverpoint mode { bins zero = {0}; }
  endgroup

  covergroup cg_ret @@(begin C::t_ret or end C::t_ret);
    cp: coverpoint mode { bins zero = {0}; bins two = {2}; }
  endgroup

  covergroup cg_fret @@(begin C::f_r or end C::f_r);
    cp: coverpoint mode { bins zero = {0}; bins seven = {7}; }
  endgroup

  covergroup cg_strobe @@(end C::t_m);
    type_option.strobe = 1;
    cp: coverpoint mode { bins zero = {0}; bins one = {1}; }
  endgroup

  cg_task cgt = new;
  cg_func cgf = new;
  cg_ret cgr = new;
  cg_fret cgfr = new;
  cg_strobe cgs = new;

  task chk(string what, real got, real want);
    if (got != want) begin
      $display("FAIL: %s: got %f want %f", what, got, want);
      errors += 1;
    end
  endtask

  initial begin
    chk("no sampling before any call", cgt.get_inst_coverage(), 0.0);

    // A same-named method in another class must not trigger samples.
    r = D::f_m(0);
    D::t_m();
    chk("D::f_m leaves cg_func untouched", cgf.get_inst_coverage(), 0.0);
    chk("D::t_m leaves cg_task untouched", cgt.get_inst_coverage(), 0.0);
    if (mode !== 9) begin
      $display("FAIL: D::t_m body did not run (mode=%0d)", mode);
      errors += 1;
    end

    // End edge on a static function; return value passes through.
    mode = 0;
    r = C::f_m(5);
    if (r !== 5) begin
      $display("FAIL: C::f_m returned %0d", r);
      errors += 1;
    end
    chk("C::f_m end edge samples", cgf.get_inst_coverage(), 100.0);

    // Both edges on a static task: begin sees mode=0, end sees mode=1.
    mode = 0;
    C::t_m();
    chk("C::t_m begin and end edges sample",
        cgt.get_inst_coverage(), 100.0);

    // An explicit return skips the end event sample.
    mode = 0;
    C::t_ret();
    if (mode !== 2) begin
      $display("FAIL: C::t_ret body did not run (mode=%0d)", mode);
      errors += 1;
    end
    chk("C::t_ret begin sampled, end skipped by return",
        cgr.get_inst_coverage(), 50.0);

    // A function exiting via explicit return samples only the begin edge.
    mode = 0;
    r = C::f_r(3);
    if (r != 3 || mode != 7) begin
      $display("FAIL: C::f_r returned %0d mode=%0d", r, mode);
      errors += 1;
    end
    chk("C::f_r begin sampled, end skipped by return",
        cgfr.get_inst_coverage(), 50.0);

    // With strobe enabled, the block-event sample is still immediate.
    mode = 0;
    C::t_m();
    chk("strobe group samples immediately",
        cgs.get_inst_coverage(), 50.0);

    if (errors == 0)
      $display("PASS");
    else
      $display("FAIL: %0d checks failed", errors);
    $finish;
  end
endmodule
