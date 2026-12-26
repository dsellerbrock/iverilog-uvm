// IEEE 1800-2017/2023 7.5, 7.10: assigning a whole queue property copies
// the value.  Check the copy and self-assignment behavior without relying on
// a CPU-time ratio, which depends on machine load and queue implementation.
class issue4605_holder;
  int q[$];
endclass

module tb;
  issue4605_holder c;
  int src[$];
  int local_q[$];

  initial begin
    c = new;
    for (int i = 0; i < 10000; i++) src.push_back(i);
    c.q = src;
    local_q = src;
    src[0] = -1;
    src[src.size()-1] = -2;
    if (c.q.size() != 10000 || local_q.size() != 10000
        || c.q[0] != 0 || c.q[c.q.size()-1] != 9999
        || local_q[0] != 0 || local_q[local_q.size()-1] != 9999) begin
      $display("FAIL copy independence");
      $finish(1);
    end
    c.q[0] = 7;
    if (local_q[0] != 0 || src[0] != -1) begin
      $display("FAIL local independence");
      $finish(1);
    end
    c.q = c.q;
    if (c.q.size() != 10000 || c.q[0] != 7
        || c.q[c.q.size()-1] != 9999) begin
      $display("FAIL self assignment");
      $finish(1);
    end
    $display("sizes %0d %0d last %0d %0d", c.q.size(), local_q.size(),
             c.q[c.q.size()-1], local_q[local_q.size()-1]);
    $display("copy_independent=1");
    $display("PASSED");
    $finish(0);
  end
endmodule
