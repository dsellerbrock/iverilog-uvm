// IEEE 1800-2017/2023 19.3: a class-embedded covergroup declaration event
// can name a class property with a posedge/negedge edge specifier. Each
// covergroup instance samples only on edges of its owning object's property.
class issue4678_holder;
  bit clk;
  bit [1:0] v;
  covergroup pos_cg @(posedge clk);
    cp: coverpoint v { bins b[] = {0, 1, 2, 3}; }
  endgroup
  covergroup neg_cg @(negedge clk);
    cp: coverpoint v { bins b[] = {0, 1, 2, 3}; }
  endgroup
  function new();
    pos_cg = new;
    neg_cg = new;
  endfunction
endclass

module issue4678_class_property_covergroup_event;
  issue4678_holder a;
  issue4678_holder b;
  int failed = 0;

  task check(string label, bit ok);
    if (!ok) begin
      $display("FAIL %0s", label);
      failed = 1;
    end
  endtask

  initial begin
    a = new;
    b = new;
    a.v = 0;
    b.v = 3;
    #1;
    check("no initial edge", a.pos_cg.get_inst_coverage() == 0.0
          && b.pos_cg.get_inst_coverage() == 0.0
          && a.neg_cg.get_inst_coverage() == 0.0
          && b.neg_cg.get_inst_coverage() == 0.0);

    b.v = 1;
    b.clk = 1;                 // posedge b: bin 1
    #1;
    check("b posedge only", b.pos_cg.get_inst_coverage() == 25.0
          && a.pos_cg.get_inst_coverage() == 0.0
          && b.neg_cg.get_inst_coverage() == 0.0);

    a.clk = 1;                 // posedge a: bin 0
    #1;
    check("a posedge owner", a.pos_cg.get_inst_coverage() == 25.0
          && b.pos_cg.get_inst_coverage() == 25.0);

    b.v = 2;
    b.clk = 0;                 // negedge b: bin 2, no posedge sample
    #1;
    check("b negedge only", b.neg_cg.get_inst_coverage() == 25.0
          && a.neg_cg.get_inst_coverage() == 0.0
          && b.pos_cg.get_inst_coverage() == 25.0);

    a.v = 3;
    a.clk = 0;                 // negedge a: bin 3
    #1;
    check("a negedge owner", a.neg_cg.get_inst_coverage() == 25.0
          && b.neg_cg.get_inst_coverage() == 25.0);

    b.v = 1;
    b.clk = 0;                 // value change without edge
    #1;
    check("no edge on same level", b.neg_cg.get_inst_coverage() == 25.0
          && b.pos_cg.get_inst_coverage() == 25.0);

    b.v = 3;
    b.clk = 1;                 // posedge b: bin 3, positive coverage now 50
    #1;
    check("b second posedge", b.pos_cg.get_inst_coverage() == 50.0
          && b.neg_cg.get_inst_coverage() == 25.0);

    if (!failed)
      $display("PASSED");
    $finish(0);
  end
endmodule
