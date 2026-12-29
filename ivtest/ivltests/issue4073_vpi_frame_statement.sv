// IEEE 1800-2017 37.40-37.41 and IEEE 1800-2023 37.42-37.43:
// frame parent, origin, active statement and source call-site tracking.
module issue4073_vpi_frame_statement;
  class B;
    virtual task automatic vm();
      $vpi4073probe("method_B", "issue4073_vpi_frame_statement.B.vm");
    endtask
  endclass
  class D extends B;
    virtual task automatic vm();
      $vpi4073probe("method_D", "issue4073_vpi_frame_statement.D.vm");
    endtask
  endclass
  function automatic int fcall(input int x);
    $vpi4073probe("function_expr", "issue4073_vpi_frame_statement.fcall");
    return x + 1;
  endfunction
  task automatic leaf(input int id);
    if (id == 1)
      $vpi4073probe("leaf_a", "issue4073_vpi_frame_statement.leaf");
    else
      $vpi4073probe("leaf_b", "issue4073_vpi_frame_statement.leaf");
  endtask
  task automatic inner;
    $vpi4073probe("inner_probe", "issue4073_vpi_frame_statement.inner");
  endtask
  task automatic outer(input B b);
    int r;
    $vpi4073probe("outer_first", "issue4073_vpi_frame_statement.outer");
    inner();
    $vpi4073probe("outer_after_inner", "issue4073_vpi_frame_statement.outer");
    leaf(1);
    leaf(2);
    r = fcall(3);
    $vpi4073probe("after_function", "issue4073_vpi_frame_statement.outer");
    b.vm();
    $vpi4073probe("after_method", "issue4073_vpi_frame_statement.outer");
  endtask
  B b;
  D d;
  initial begin
    d = new;
    b = d;
    outer(b);
    $display("SV PASS");
    $vpi4073report;
    $finish;
  end
endmodule
