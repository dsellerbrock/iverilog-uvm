module issue4664_covergroup_ref_event_or;
  bit clka, clkb;
  bit v;

  covergroup two(ref bit a, ref bit b) @(posedge a or posedge b);
    coverpoint v { bins z = {0}; bins o = {1}; }
  endgroup

  two c = new(clka, clkb);

  initial begin
    #1; v = 0; clkb = 1;
    #1; $display("AFTER_B=%0.1f", c.get_inst_coverage());
    #1; v = 1; clka = 1;
    #1; $display("AFTER_A=%0.1f", c.get_inst_coverage());
  end
endmodule
