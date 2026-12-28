// IEEE 1800-2017/2023 17.5: checker always_ff operands are classified in the
// caller scope after binding actuals. Each variable leaf used by the event
// control is live; other leaves and select indices are sampled. This applies
// through event-formal forwarding and compound value actuals.
checker ck_single(event ev, input logic [1:0] v, output logic [1:0] q);
  always_ff @(ev) q <= v;
endchecker

checker ck_inner(event ev, input logic [1:0] v, output logic [1:0] q);
  always_ff @(ev) q <= v;
endchecker

checker ck_outer(event e, input logic [1:0] v, output logic [1:0] q);
  ck_inner u_inner(e, v, q);
endchecker

checker ck_narrow_inner(event e, input logic [3:0] v, output logic [3:0] q);
  always_ff @(e) q <= v;
endchecker

checker ck_narrow_outer(event e, input logic [1:0] v, output logic [3:0] q);
  ck_narrow_inner u_inner(e, {2'b00, v}, q);
endchecker

module issue4050_checker_event_actual_bindings;
  logic rst_a = 0, d_a = 0;
  logic [1:0] q10, q01;
  ck_single c10(posedge rst_a, {rst_a, d_a}, q10);
  ck_single c01(posedge rst_a, {d_a, rst_a}, q01);

  logic clk_b = 0, d_b = 0;
  logic [1:0] qcomp;
  ck_single ccomp(posedge clk_b, {clk_b, d_b}, qcomp);

  logic clk_c = 0, rst_c = 1;
  logic [1:0] qor;
  ck_single cor(posedge clk_c or negedge rst_c, {rst_c, clk_c}, qor);

  logic rst_d = 0, d_d = 0;
  logic [1:0] qf10, qf01;
  ck_outer f10(posedge rst_d, {rst_d, d_d}, qf10);
  ck_outer f01(posedge rst_d, {d_d, rst_d}, qf01);

  logic clk_n = 0;
  logic [3:0] q_n;
  ck_narrow_outer cn(posedge clk_n, 4'b1111, q_n);

  int errors = 0;

  task automatic check4(input logic [3:0] got, want, input string label);
    if (got !== want) begin
      $display("FAILED %s t=%0t got=%b want=%b", label, $time, got, want);
      errors += 1;
    end
  endtask

  task automatic check(input logic [1:0] got, want, input string label);
    if (got !== want) begin
      $display("FAILED %s t=%0t got=%b want=%b", label, $time, got, want);
      errors += 1;
    end
  endtask

  initial begin
    // The live reset leaf changes in the event slot; the data leaf is sampled.
    #5 rst_a = 1; d_a = 1;
    #1 check(q10, 2'b10, "single {rst,d}");
    check(q01, 2'b01, "single {d,rst}");

    // A live event operand and a sampled data operand in the same actual.
    #4 clk_b = 1; d_b = 1;
    #1 check(qcomp, 2'b10, "compound live clk sampled d");

    // Event list with two live leaves, then a negedge event whose leaves are 0.
    #4 clk_c = 1;
    #1 check(qor, 2'b11, "or list clk");
    #4 clk_c = 0;
    #1 rst_c = 0;
    #1 check(qor, 2'b00, "or list negedge rst");

    // Event and value formals forwarded through an outer checker instance.
    #4 rst_d = 1; d_d = 1;
    #1     check(qf10, 2'b10, "forwarded {rst,d}");
    check(qf01, 2'b01, "forwarded {d,rst}");

    // Every formal on the forwarding path converts the actual; the outer
    // two-bit formal truncates before the inner four-bit formal widens.
    #4 clk_n = 1;
    #1 check4(q_n, 4'b0011, "nested narrow outer formal");

    if (errors == 0) $display("PASSED");
  end
endmodule
