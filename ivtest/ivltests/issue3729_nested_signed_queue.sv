// IEEE 1800-2017/2023 21.2.1.6: %p prints an array as an assignment
// pattern. A signed integral element keeps its signed value at every
// nesting depth, including a queue inside a fixed array.
module issue3729_nested_signed_queue;
  int fa[2][$];
  int qq[$][$];
  int other[$];
  string text;

  task check(input string what, input string got, input string want);
    if (got != want)
      $fatal(1, "%s: got %s want %s", what, got, want);
  endtask

  initial begin
    fa[0].push_back(-7);
    fa[1].push_back(-9);
    qq.push_back('{ -3, 5 });
    other.push_back(-1);

    text = $sformatf("%p", other);
    check("queue", text, "'{-1}");
    text = $sformatf("%p", fa[0]);
    check("fixed word", text, "'{-7}");
    text = $sformatf("%p", fa);
    check("fixed of queues", text, "'{'{-7}, '{-9}}");
    text = $sformatf("%p", qq);
    check("queue of queues", text, "'{'{-3, 5}}");

    $display("PASSED");
    $finish(0);
  end
endmodule
