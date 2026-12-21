// IEEE 1800-2017/2023 17.2/17.3 and 17.5: a checker event formal accepts
// an event expression, including an `or' list. The reset variable used in
// the event control is read live through its formal data port, while an
// unrelated data input is sampled from the Preponed region.
checker ck(event ev, input logic rst_i, input logic [1:0] d_i,
           output logic [1:0] q);
  always_ff @(ev)
    if (!rst_i) q <= 2'b00;
    else q <= d_i;
endchecker

module issue3387_checker_event_or;
  logic clk = 0, rst = 1;
  logic [1:0] d = 2'b01, q;
  int errors = 0;

  ck c(posedge clk or negedge rst, rst, d, q);

  task automatic expect_q(input logic [1:0] want);
    if (q !== want) begin
      $display("FAILED: t=%0t q=%b want=%b", $time, q, want);
      errors += 1;
    end
  endtask

  initial begin
    // d changes in the same slot as the clock edge, so the checker sees the
    // sampled old value 01.
    #5 clk = 1; d = 2'b11;
    #1 expect_q(2'b01);
    // Negedge rst is in the event-expression list; rst_i is live, so the
    // reset branch sees the new value 0.
    #3 rst = 0;
    #1 expect_q(2'b00);
    #3 rst = 1; clk = 0;
    #1 clk = 1;
    #1 expect_q(2'b11);
    if (errors == 0) $display("PASSED");
  end
endmodule
