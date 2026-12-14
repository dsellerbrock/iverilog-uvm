// IEEE 1800-2017/2023 4.9.1, 6.8 Table 6-7 and 9.4.2: a two-state `bit`
// interface member holds 0 by default, so a tri driven from it keeps its
// pre-time-0 z value until the first evaluated result arrives. An always
// block that starts at time 0 therefore arms on z and sees exactly one
// z-to-0 negedge. The plain `assign t = two_state_var` shape already does
// this; a continuous assignment that reads the member through a virtual
// interface port must do it too.
interface bus_if;
  bit rst;
endinterface

module dev(bus_if bus);
  tri rst;
  assign rst = bus.rst;
  int negs = 0;
  int poses = 0;

  always @(negedge rst) negs++;
  always @(posedge rst) poses++;

  initial #1 begin
    if (rst !== 1'b0)
      $fatal(1, "t1 rst=%b", rst);
    if (negs != 1)
      $fatal(1, "t0 negedge count %0d, want 1", negs);
    if (poses != 0)
      $fatal(1, "t0 posedge count %0d, want 0", poses);
  end
endmodule

module top;
  bus_if bus();
  bus_if bus2();
  dev d(.bus(bus));
  dev d2(.bus(bus2));

  // An equal time-zero write to the default 0 must not add an edge.
  initial bus2.rst = 1'b0;

  initial begin
    #2 bus.rst = 1;
    #2 bus.rst = 0;
    #2 begin
      if (d.rst !== 1'b0)
        $fatal(1, "later rst=%b", d.rst);
      if (d.negs != 2)
        $fatal(1, "later negedges %0d, want 2", d.negs);
      if (d.poses != 1)
        $fatal(1, "later posedges %0d, want 1", d.poses);
      if (d2.negs != 1 || d2.poses != 0)
        $fatal(1, "second interface negs=%0d poses=%0d, want 1 and 0",
               d2.negs, d2.poses);
      $display("PASSED");
    end
  end
endmodule
