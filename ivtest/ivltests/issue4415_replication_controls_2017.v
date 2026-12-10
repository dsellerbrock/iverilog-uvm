/* IEEE 1800-2017/2023 10.9: a replicated assignment pattern with members
   keeps its count and member order. */
module top;
  int q[$];
  integer i;
  initial begin
    q = '{2{7,11}};
    if (q.size() != 4) begin
      $display("FAILED: size %0d", q.size());
      $finish;
    end
    for (i = 0; i < 4; i = i + 1)
      if (q[i] != ((i % 2) ? 11 : 7)) begin
        $display("FAILED: q[%0d]=%0d", i, q[i]);
        $finish;
      end
    $display("PASSED");
    $finish;
  end
endmodule
