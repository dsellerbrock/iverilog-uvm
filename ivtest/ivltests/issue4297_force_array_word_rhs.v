module top;
  logic [7:0] mem [1:2];
  logic [1:0] out;
  bit ok = 1;

  task automatic check_step(input int step, input logic [1:0] expected);
    if (!$issue4297_check(step)) ok = 0;
    if (out !== expected) begin
      $display("FAIL forced value at step %0d: out=%b", step, out);
      ok = 0;
    end
  endtask

  initial begin : lexical
    $issue4297_setup;
    mem[1] = 8'ha3;
    mem[2] = 8'h00;
    force out = mem[1][5:4];
    #1;
    check_step(0, 2'b10);
    mem[1] = 8'h4e;
    #1;
    check_step(1, 2'b00);
    mem[1] = 8'b00xz1010;
    #1;
    check_step(2, 2'bxz);
    release out;
    #1;
    if (ok) $display("PASS issue4297 force array word RHS");
    else $display("FAIL issue4297 force array word RHS");
  end
endmodule
