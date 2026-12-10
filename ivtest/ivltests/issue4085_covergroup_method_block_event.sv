module issue4085_covergroup_method_block_event;
  // IEEE 1800-2017/2023 19.3: class-qualified static method block
  // events. No object of the class is ever constructed.
  int mode = 0;
  int r;

  class C;
    static function int f_m(int x);
      f_m = x;
    endfunction

    static function int f_r(int x);
      mode = 7;
      return x;
    endfunction

    static task t_m();
      mode = 1;
    endtask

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

  covergroup cg_fret @@(begin C::f_r or end C::f_r);
    cp: coverpoint mode { bins zero = {0}; bins seven = {7}; }
  endgroup

  covergroup cg_ret @@(begin C::t_ret or end C::t_ret);
    cp: coverpoint mode { bins zero = {0}; bins two = {2}; }
  endgroup

  covergroup cg_strobe @@(end C::t_m);
    type_option.strobe = 1;
    cp: coverpoint mode { bins zero = {0}; bins one = {1}; }
  endgroup

  cg_task cgt = new;
  cg_func cgf = new;
  cg_fret cgfr = new;
  cg_ret cgr = new;
  cg_strobe cgs = new;

  initial begin
    if (cgt.get_inst_coverage() != 0.0)
      $fatal(1, "sampled before any call");

    r = D::f_m(0);
    D::t_m();
    if (cgf.get_inst_coverage() != 0.0)
      $fatal(1, "D::f_m triggered C::f_m block event");
    if (cgt.get_inst_coverage() != 0.0)
      $fatal(1, "D::t_m triggered C::t_m block event");
    if (mode != 9)
      $fatal(1, "D::t_m body did not run");

    mode = 0;
    r = C::f_m(5);
    if (r != 5)
      $fatal(1, "C::f_m returned %0d", r);
    if (cgf.get_inst_coverage() != 100.0)
      $fatal(1, "end C::f_m did not sample the function");

    mode = 0;
    C::t_m();
    if (cgt.get_inst_coverage() != 100.0)
      $fatal(1, "begin/end C::t_m did not sample both edges");

    mode = 0;
    r = C::f_r(3);
    if (r != 3 || mode != 7)
      $fatal(1, "C::f_r returned %0d mode=%0d", r, mode);
    if (cgfr.get_inst_coverage() != 50.0)
      $fatal(1, "explicit return in C::f_r did not skip the end sample");

    mode = 0;
    C::t_ret();
    if (mode != 2)
      $fatal(1, "C::t_ret body did not run");
    if (cgr.get_inst_coverage() != 50.0)
      $fatal(1, "explicit return in C::t_ret did not skip the end sample");

    mode = 0;
    C::t_m();
    if (cgs.get_inst_coverage() != 50.0)
      $fatal(1, "strobe covergroup did not sample immediately");

    $display("PASSED");
    $finish;
  end
endmodule
