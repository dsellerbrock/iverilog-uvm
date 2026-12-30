module issue4665_covergroup_ref_function_new;
  bit clk;
  bit v;

  covergroup cg(ref bit ck) @(posedge ck);
    coverpoint v { bins z = {0}; bins o = {1}; }
  endgroup

  cg c, d;

  function automatic cg mk();
    cg r = new(clk);
    return r;
  endfunction

  initial begin
    c = mk();
    d = mk();
    $display("two instances %0d", c != d);
    #1; v = 0; clk = 1;
    #1; $display("coverage %0.1f %0.1f",
                 c.get_inst_coverage(), d.get_inst_coverage());
  end
endmodule
