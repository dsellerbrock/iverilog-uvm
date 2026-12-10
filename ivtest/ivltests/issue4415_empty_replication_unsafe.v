/* IEEE 1800-2017/2023 10.9: a replicated pattern with an empty member list
   is a warning under -gcommercial-unsafe and keeps its historical meaning
   of an empty container. */
module top;
  int q[$];
  initial begin
    q.push_back(5);
    q = '{2{}};       // warning, historical empty container
    if (q.size() != 0) begin
      $display("FAILED: queue not cleared, size %0d", q.size());
      $finish;
    end
    $display("PASSED");
    $finish;
  end
endmodule
