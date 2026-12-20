// IEEE 1800 37.62/37.64 assignment LHS/RHS relations: a source assignment
// remains one node with its original operands when lowering splits a timed
// blocking assignment or expands a compound assignment. Timed updates still
// use the value captured before the source changes.
module top;
  reg clk = 1'b0;
  reg [7:0] src;
  reg [7:0] dst_delay;
  reg [7:0] dst_event;
  reg [7:0] dst_nba;
  reg [7:0] dst_add = 8'h20;

  always #5 clk = ~clk;

  task run;
    begin
      src = 8'h11;
      dst_delay = #2 src;
      src = 8'h22;
      dst_event = @(posedge clk) src;
      src = 8'h33;
      dst_nba <= #2 src;
      src = 8'h44;
      dst_add += src;
      @(posedge clk);
      $issue4291_check;
      $finish(0);
    end
  endtask

  initial run;
endmodule
