/* IEEE 1800-2017/2023 7.9.11 and 7.10: an assignment pattern with only a
   default member creates no associative-array entries, and {} clears a
   queue. Both forms stay legal. */
module top;
  typedef int map_t[string];
  map_t m;
  int q[$];

  initial begin
    m = '{default:42};
    if (m.num() != 0) begin
      $display("FAILED: default pattern created %0d entries", m.num());
      $finish;
    end

    q.push_back(1);
    q.push_back(2);
    q = {};
    if (q.size() != 0) begin
      $display("FAILED: queue not cleared, size %0d", q.size());
      $finish;
    end
    $display("PASSED");
    $finish;
  end
endmodule
