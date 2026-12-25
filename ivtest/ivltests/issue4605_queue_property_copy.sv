// IEEE 1800-2017/2023 7.5, 7.10: assigning a whole queue property copies
// the value.  The old value snapshot is not needed for container properties
// because the assignment replaces the container object.
class issue4605_holder;
  int q[$];
endclass

module tb;
  issue4605_holder c;
  int src[$];
  int local_q[$];

  initial begin
    c = new;
    for (int i = 0; i < 100000; i++) src.push_back(i);
    c.q = src;
    local_q = src;
    for (int r = 0; r < 3; r++) begin
      $bench_start;
      for (int k = 0; k < 200; k++) c.q = src;
      $prop_stop;
      $bench_start;
      for (int k = 0; k < 200; k++) local_q = src;
      $local_stop;
    end
    $display("sizes %0d %0d last %0d %0d", c.q.size(), local_q.size(),
             c.q[c.q.size()-1], local_q[local_q.size()-1]);
    $bench_report;
    $display("PASSED");
    $finish(0);
  end
endmodule
