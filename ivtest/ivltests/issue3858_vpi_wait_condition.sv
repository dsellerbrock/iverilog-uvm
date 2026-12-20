module top;
  localparam [3:0] P = 4'b0011;
  logic [3:0] vec;
  logic a, b, sel;
  int result;

  task automatic wait_vec;
    wait (vec) result = 1;
  endtask

  task automatic wait_and;
    wait (a && b) result = 2;
  endtask

  task automatic wait_unary;
    wait (!a) result = 3;
  endtask

  task automatic wait_ternary;
    wait (sel ? a : b) result = 4;
  endtask

  task automatic wait_param;
    wait (P) result = 5;
  endtask

  task automatic wait_true;
    wait (1) result = 6;
  endtask

  task automatic wait_four;
    wait (4'b10xz) result = 7;
  endtask

  task automatic wait_false;
    wait (0) result = 8;
  endtask

  initial begin
    vec = 4'b0000;
    a = 1'b1;
    b = 1'b0;
    sel = 1'b1;
    result = 0;
    $issue3858_check_before;

    wait_true();
    if (result != 6) $fatal(1, "wait(1) body result");
    wait_param();
    if (result != 5) $fatal(1, "wait(P) body result");
    wait_four();
    if (result != 7) $fatal(1, "wait(4'b10xz) body result");

    result = 0;
    fork
      wait_vec();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(vec) released early");
    vec = 4'b1010;
    #1;
    if (result != 1) $fatal(1, "wait(vec) did not release");

    result = 0;
    fork
      wait_unary();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(!a) released early");
    a = 1'b0;
    #1;
    if (result != 3) $fatal(1, "wait(!a) did not release");

    b = 1'b1;
    result = 0;
    fork
      wait_ternary();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(sel ? a : b) released early");
    sel = 1'b0;
    #1;
    if (result != 4) $fatal(1, "wait(sel ? a : b) did not release");

    result = 0;
    fork
      wait_and();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(a && b) released early");
    a = 1'b1;
    #1;
    if (result != 2) $fatal(1, "wait(a && b) did not release");

    $issue3858_check_after;
    $display("PASSED");
    $finish;
  end
endmodule
