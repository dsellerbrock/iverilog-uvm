// Issue #3502: an undelayed explicit continuous assignment from a
// four-state variable with a declaration initializer must deliver its
// value as a time-zero Active event, matching constants, expressions,
// gates, and variables set in an initial block.
module tb;

  integer errors = 0;

  logic e = 1'b1;
  wire w1;
  assign w1 = e;
  integer n1 = 0;
  always @(w1) begin
    n1 += 1;
    if ($time == 0 && w1 !== 1'b1) begin
      $display("FAILED w1 event value=%b time=%0t", w1, $time);
      errors += 1;
    end
  end

  logic v4;
  assign v4 = e;
  integer n4 = 0;
  always @(v4) begin
    n4 += 1;
    if ($time == 0 && v4 !== 1'b1) begin
      $display("FAILED v4 event value=%b time=%0t", v4, $time);
      errors += 1;
    end
  end

  wire w10;
  assign w10 = e;
  integer n10 = 0;
  always @(posedge w10) begin
    n10 += 1;
    if ($time == 0 && w10 !== 1'b1) begin
      $display("FAILED w10 posedge value=%b time=%0t", w10, $time);
      errors += 1;
    end
  end

  logic g = 1'b0;
  wire w11;
  assign w11 = g;
  integer n11 = 0;
  always @(w11) begin
    n11 += 1;
    if ($time == 0 && w11 !== 1'b0) begin
      $display("FAILED w11 event value=%b time=%0t", w11, $time);
      errors += 1;
    end
  end

  initial begin
    #1;
    if (n1 != 1 || n4 != 1 || n10 != 1 || n11 != 1) begin
      $display("FAILED time-zero event counts n1=%0d n4=%0d n10=%0d n11=%0d",
               n1, n4, n10, n11);
      errors += 1;
    end
    if (w1 !== 1'b1 || v4 !== 1'b1 || w10 !== 1'b1 || w11 !== 1'b0) begin
      $display("FAILED time-zero values w1=%b v4=%b w10=%b w11=%b",
               w1, v4, w10, w11);
      errors += 1;
    end

    e = 1'b0;
    g = 1'b1;
    #1;
    if (n1 != 2 || n4 != 2 || n10 != 1 || n11 != 2) begin
      $display("FAILED later event counts n1=%0d n4=%0d n10=%0d n11=%0d",
               n1, n4, n10, n11);
      errors += 1;
    end
    if (w1 !== 1'b0 || v4 !== 1'b0 || w10 !== 1'b0 || w11 !== 1'b1) begin
      $display("FAILED later values w1=%b v4=%b w10=%b w11=%b",
               w1, v4, w10, w11);
      errors += 1;
    end

    if (errors == 0)
      $display("PASSED");
    else
      $fatal(1, "FAILED: %0d checks", errors);
    $finish;
  end

endmodule
