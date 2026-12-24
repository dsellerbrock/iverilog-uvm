// #4550: source property graphs preserve implication/followed-by kinds,
// until/within operators, fixed-length intersect/throughout, repetition
// bounds as operands, and named-property graphs. The C probe checks the
// public VPI op types and operand layouts.
module top;
  logic clk = 0, a = 1, b = 0, c = 0, d = 0;

  property p_named;
    (a or b) ##2 c;
  endproperty

  property p_args(x, y);
    (x or y) ##2 c;
  endproperty

  property p_args_plain(x, y);
    x ##2 y;
  endproperty

  ap_ov: assert property (@(posedge clk) (a ##2 b) |-> (c ##3 d));
  ap_nov: assert property (@(posedge clk) (a ##2 b) |=> (c ##3 d));
  ap_follow_ov: assert property (@(posedge clk) (a ##1 b) #-# c);
  ap_follow_nov: assert property (@(posedge clk) (a ##1 b) #=# c);
  ap_and: assert property (@(posedge clk) (a ##1 b) and (c ##1 d));
  ap_intersect: assert property (@(posedge clk) (a ##1 b) intersect (c ##1 d));
  ap_within: assert property (@(posedge clk) (a ##1 b) within (c ##2 d));
  ap_throughout: assert property (@(posedge clk) a throughout (b ##1 c));
  ap_until: assert property (@(posedge clk) a until b);
  ap_goto: assert property (@(posedge clk) a[->2]);
  ap_nc: assert property (@(posedge clk) a[=2]);
  ap_named: assert property (@(posedge clk) p_named);
  ap_named_args: assert property (@(posedge clk) p_args(a, b));
  ap_named_plain: assert property (@(posedge clk) p_args_plain(a, b));
  ap_nested: assert property (@(posedge clk) a |-> (b |=> c));
  ap_nested2: assert property (@(posedge clk) a |=> (b |-> c));
  ap_se: assert property (@(posedge clk) a |-> s_eventually b);
  ap_se_nov: assert property (@(posedge clk) a |=> s_eventually b);
  ap_s_until: assert property (@(posedge clk) a s_until b);
  ap_s_until_with: assert property (@(posedge clk) a s_until_with b);
  ap_until_with: assert property (@(posedge clk) a until_with b);
  ap_prop_follow: assert property (@(posedge clk) (a ##1 b) #-# (c |-> d));

  initial begin
    #1;
    $display("ISSUE4550 PASSED");
    $finish(0);
  end
endmodule
