// IEEE 1800-2023 19.4.1: a derived covergroup's added coverpoints and
// iff guards may use inherited 4-state and wide sample() arguments when
// the group is sampled through a base-class handle.
module top;
  class base4;
    covergroup g4 with function sample(logic [3:0] x, bit en);
      px: coverpoint x;
    endgroup
    function new(); g4 = new; endfunction
  endclass

  class derived4 extends base4;
    covergroup extends g4;
      p4: coverpoint x { bins lo = {[0:7]}; bins hi = {[8:15]}; }
      pe: coverpoint x + 1 { bins two = {2}; bins ten = {10}; }
      pg: coverpoint x[0] iff (en) { bins zero = {0}; bins one = {1}; }
    endgroup
    function new(); super.new(); endfunction
  endclass

  class basew;
    covergroup gw with function sample(logic [127:0] y, bit en);
      py: coverpoint y;
    endgroup
    function new(); gw = new; endfunction
  endclass

  class derivedw extends basew;
    covergroup extends gw;
      pw: coverpoint y { bins lo = {[0:127]}; bins hi = {[128:255]}; }
      pwg: coverpoint y[0] iff (en) { bins zero = {0}; bins one = {1}; }
    endgroup
    function new(); super.new(); endfunction
  endclass

  derived4 d4;
  base4 h4;
  derivedw dw;
  basew hw;
  int errors = 0;

  task automatic check(string what, real got, real want);
    if (got < want - 0.01 || got > want + 0.01) begin
      errors += 1;
      $display("FAILED %s: %0.2f, expected %0.2f", what, got, want);
    end
  endtask

  initial begin
    d4 = new;
    h4 = d4;
    h4.g4.sample(4'd9, 1'b1);
    check("p4 first", d4.g4.p4.get_inst_coverage(), 50.0);
    check("pe first", d4.g4.pe.get_inst_coverage(), 50.0);
    check("pg enabled", d4.g4.pg.get_inst_coverage(), 50.0);
    h4.g4.sample(4'd8, 1'b0);
    check("p4 still hi", d4.g4.p4.get_inst_coverage(), 50.0);
    check("pe second", d4.g4.pe.get_inst_coverage(), 50.0);
    check("pg masked", d4.g4.pg.get_inst_coverage(), 50.0);
    h4.g4.sample(4'd0, 1'b1);
    check("p4 second bin", d4.g4.p4.get_inst_coverage(), 100.0);
    check("pe still half", d4.g4.pe.get_inst_coverage(), 50.0);
    check("pg second bin", d4.g4.pg.get_inst_coverage(), 100.0);
    h4.g4.sample(4'd1, 1'b1);
    check("pe second bin", d4.g4.pe.get_inst_coverage(), 100.0);

    dw = new;
    hw = dw;
    hw.gw.sample(128'd9, 1'b1);
    check("pw first", dw.gw.pw.get_inst_coverage(), 50.0);
    check("pwg enabled", dw.gw.pwg.get_inst_coverage(), 50.0);
    hw.gw.sample(128'd8, 1'b0);
    check("pw second", dw.gw.pw.get_inst_coverage(), 50.0);
    check("pwg masked", dw.gw.pwg.get_inst_coverage(), 50.0);
    hw.gw.sample(128'd200, 1'b1);
    check("pw second bin", dw.gw.pw.get_inst_coverage(), 100.0);
    check("pwg second bin", dw.gw.pwg.get_inst_coverage(), 100.0);

    if (errors == 0) $display("PASS");
  end
endmodule
