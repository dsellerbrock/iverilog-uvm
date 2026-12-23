package p1;
  checker c(input logic clk, input logic a, output int actions);
    c1: cover property (@(posedge clk) a) actions = actions + 1;
  endchecker
endpackage

package p2;
  checker c(input logic clk, input logic a, output int actions,
            output int inner_actions);
    p1::c inner(.clk(clk), .a(a), .actions(inner_actions));
    c2: cover property (@(posedge clk) a) actions = actions + 1;
  endchecker
endpackage

package re_a;
  import p1::c;
  export p1::c;
endpackage

package re_b;
  import p1::c;
  export p1::c;
endpackage

module explicit_target;
  int actions;
  import p1::c;
  logic clk = 0;
  logic a = 1;
  always #5 clk = ~clk;
endmodule
bind explicit_target c explicit_bound(.clk(clk), .a(a), .actions(actions));

module realized_target;
  int actions;
  int bound_actions;
  import p1::*;
  logic clk = 0;
  logic a = 1;
  always #5 clk = ~clk;
  c already_realized(.clk(clk), .a(a), .actions(actions));
endmodule
bind realized_target c wildcard_bound(.clk(clk), .a(a), .actions(bound_actions));

module wildcard_import_target;
  int actions;
  import p1::*;
  logic clk = 0;
  logic a = 1;
  always #5 clk = ~clk;
  c imported(.clk(clk), .a(a), .actions(actions));
endmodule

module explicit_import_target;
  int p2_actions;
  int inner_actions;
  import p2::c;
  logic clk = 0;
  logic a = 1;
  always #5 clk = ~clk;
  c imported_p2(.clk(clk), .a(a), .actions(p2_actions),
                .inner_actions(inner_actions));
endmodule

module reexport_target;
  int actions;
  import re_a::*;
  import re_b::*;
  logic clk = 0;
  logic a = 1;
  always #5 clk = ~clk;
  c reexported(.clk(clk), .a(a), .actions(actions));
endmodule

module c;
  initial $display("real module c ran");
endmodule

module issue4305_package_checkers;
  logic clk = 0;
  logic a = 1;
  int direct_p1_actions;
  int direct_p2_actions;
  int direct_inner_actions;
  always #5 clk = ~clk;
  p1::c direct_p1(.clk(clk), .a(a), .actions(direct_p1_actions));
  p2::c direct_p2(.clk(clk), .a(a), .actions(direct_p2_actions),
                  .inner_actions(direct_inner_actions));
  explicit_target explicit_t();
  realized_target realized_t();
  wildcard_import_target wildcard_t();
  explicit_import_target explicit_import_t();
  reexport_target reexport_t();
  initial begin
    #30;
    $display("p1_actions=%0d p2_actions=%0d",
             direct_p1_actions + direct_inner_actions
             + explicit_t.actions + realized_t.actions + realized_t.bound_actions
             + wildcard_t.actions + explicit_import_t.inner_actions
             + reexport_t.actions,
             direct_p2_actions + explicit_import_t.p2_actions);
    $finish(0);
  end
endmodule
