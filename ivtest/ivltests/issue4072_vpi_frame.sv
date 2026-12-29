// IEEE 1800-2017/2023 37.41-37.42, 37.43-37.44: live VPI frame for
// automatic and static subroutine activations.
module issue4072_vpi_frame;
  class B;
    virtual task automatic m(); $frameprobe("base_method", "issue4072_vpi_frame.B.m"); endtask
  endclass
  class D extends B;
    virtual task automatic m(); $frameprobe("derived_method", "issue4072_vpi_frame.D.m"); endtask
  endclass
  class K;
    task automatic m(); $frameprobe("class_method", "issue4072_vpi_frame.K.m"); endtask
  endclass
  task automatic nested; $frameprobe("nested", "issue4072_vpi_frame.nested"); endtask
  task automatic child_disable;
    $frameprobe("child_disable", "issue4072_vpi_frame.child_disable");
    disable child_disable;
    $frameprobe("child_unreachable", "issue4072_vpi_frame.child_disable");
  endtask
  task automatic recurse(input int depth);
    if (depth == 0) begin
      $frameprobe("recurse_outer", "issue4072_vpi_frame.recurse");
      recurse(1);
      $frameprobe("recurse_outer_after", "issue4072_vpi_frame.recurse");
    end else begin
      $frameprobe("recurse_inner", "issue4072_vpi_frame.recurse");
    end
  endtask
  task automatic atask;
    $frameprobe("automatic_task", "issue4072_vpi_frame.atask");
    #1 $frameprobe("automatic_task_delay", "issue4072_vpi_frame.atask");
    nested();
    $frameprobe("automatic_task_after_nested", "issue4072_vpi_frame.atask");
    child_disable();
    $frameprobe("automatic_task_after_disable", "issue4072_vpi_frame.atask");
    recurse(0);
  endtask
  function automatic int afunc(int x);
    $frameprobe("automatic_function", "issue4072_vpi_frame.afunc");
    return x;
  endfunction
  task stask; $frameprobe("static_task", "issue4072_vpi_frame.stask"); endtask
  B b; D d; K k; int r;
  initial begin
    $frameprobe("initial_block", "");
    atask();
    $frameprobe("after_return", "");
    r = afunc(1);
    $frameprobe("after_func_return", "");
    stask();
    $frameprobe("after_static_return", "");
    k = new; k.m();
    b = new; b.m();
    d = new; b = d; b.m();
    $frameprobe("done", "");
    $display("SV PASS");
    $framereport;
    $finish;
  end
endmodule
