module tb;
  logic c = 1'bx;
  int a5[$][2] = '{'{1, 2}, '{3, 4}};
  int b5[$][2] = '{'{1, 2}, '{3, 5}};
  int short_q[$][2] = '{'{1, 2}};
  int r5[$][2];
  integer failures = 0;

  initial begin
    r5 = c ? a5 : b5;
    if (r5.size() !== 2 || r5[0][0] !== 1 || r5[0][1] !== 2 ||
        r5[1][0] !== 0 || r5[1][1] !== 0)
      failures = failures + 1;
    c = 1'bz;
    r5 = c ? a5 : b5;
    if (r5.size() !== 2 || r5[0][0] !== 1 || r5[0][1] !== 2 ||
        r5[1][0] !== 0 || r5[1][1] !== 0)
      failures = failures + 1;
    r5 = c ? a5 : short_q;
    if (r5.size() !== 0) failures = failures + 1;
    c = 1'b1;
    r5 = c ? a5 : b5;
    if (r5.size() !== 2 || r5[1][1] !== 4) failures = failures + 1;
    c = 1'b0;
    r5 = c ? a5 : b5;
    if (r5.size() !== 2 || r5[1][1] !== 5) failures = failures + 1;
    if (failures == 0) $display("PASS: queue of fixed arrays conditional");
    else begin
      $display("FAIL: queue of fixed arrays conditional: %0d checks", failures);
      $fatal(1);
    end
  end
endmodule
