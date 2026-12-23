// IEEE 1800-2017/2023 16.8, 37.49/37.51: event and assertion-specific
// formal defaults expose their declared metadata in each instance.
module inst #(parameter int W = 8);
  event tick;
  logic clk = 0, en = 1;
  sequence inner; 1'b1; endsequence
  property pbase; 1'b1; endproperty
  sequence seqwrap(
    event sev = tick,
    event sevm = posedge clk or negedge clk iff en,
    event sic = $inferred_clock,
    sequence sqs = inner);
    1'b1;
  endsequence
  property wrap(
    event ev = tick,
    event evm = posedge clk or negedge clk iff en,
    event ic = $inferred_clock,
    bit dis = $inferred_disable,
    bit restart = $inferred_restart,
    property qp = pbase,
    sequence qs = inner);
    1'b1;
  endproperty
  logic c = 0;
  assert property (@(posedge c) wrap());
endmodule

module top;
  inst #(.W(8)) u1();
  inst #(.W(16)) u2();
  initial begin
    #1 $check_property_formal_events();
    #1 $finish;
  end
endmodule
