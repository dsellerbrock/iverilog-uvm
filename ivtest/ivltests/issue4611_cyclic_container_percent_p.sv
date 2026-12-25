// Issue #4611: %p must cut repeated active objects reached through queue,
// associative-array, and dynamic-array elements instead of recursing to the
// depth limit or growing exponentially on a multi-container cycle.
class issue4611_cycle;
  int x;
  issue4611_cycle q[$];
  issue4611_cycle a[string];
  issue4611_cycle d[];
endclass

module issue4611_cyclic_container_percent_p;
  issue4611_cycle c;

  initial begin
    c = new;
    c.x = 1;
    c.q.push_back(c);
    c.a["self"] = c;
    c.d = new[1];
    c.d[0] = c;
    $display("Q %p", c.q);
    $display("A %p", c.a);
    $display("D %p", c.d);
    $display("DONE");
  end
endmodule
