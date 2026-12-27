// IEEE 1800-2017/2023 16.10(a)-(d), F.5.4: a local assigned once on a
// deterministic linear prefix can be read by read-only and/or/intersect
// branches after time has advanced.
module top;
  logic clk = 0, start = 0, start_bad = 0;
  logic a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
  int data = 3, expected = 3, expected_bad = 4;
  int cover_and = 0, fail_and = 0, fail_or = 0, fail_int = 0, fail_bad = 0;
  always #5 clk = ~clk;

  property body_and;
    int x;
    (a, x = data) ##1
      ((b && (x == expected)) ##1 e and (c && (x == expected)) ##1 f)
      ##1 d;
  endproperty
  property p_and;
    int x;
    start |-> ((a, x = data) ##1
      ((b && (x == expected)) ##1 e and (c && (x == expected)) ##1 f)
      ##1 d);
  endproperty
  property p_or;
    int x;
    start |-> ((a, x = data) ##1
      ((b && (x == expected)) ##1 e or (c && (x == expected)) ##1 f)
      ##1 d);
  endproperty
  property p_int;
    int x;
    start |-> ((a, x = data) ##1
      ((b && (x == expected)) ##1 e intersect
       (c && (x == expected)) ##1 f) ##1 d);
  endproperty
  property p_bad;
    int x;
    start_bad |-> ((a, x = data) ##1
      ((b && (x == expected_bad)) ##1 e and
       (c && (x == expected_bad)) ##1 f) ##1 d);
  endproperty

  cp: cover property (@(posedge clk) body_and) cover_and++;
  aa: assert property (@(posedge clk) p_and) ; else fail_and++;
  ao: assert property (@(posedge clk) p_or) ; else fail_or++;
  ai: assert property (@(posedge clk) p_int) ; else fail_int++;
  ab: assert property (@(posedge clk) p_bad) ; else fail_bad++;

  initial begin
    @(negedge clk); start = 1; start_bad = 1; a = 1;
    @(negedge clk); start = 0; start_bad = 0; a = 0; b = 1; c = 1;
    data = 9;
    @(negedge clk); b = 0; c = 0; e = 1; f = 1;
    @(negedge clk); e = 0; f = 0; d = 1;
    @(negedge clk); d = 0; #1;
    if (cover_and !== 1 || fail_and !== 0 || fail_or !== 0
        || fail_int !== 0 || fail_bad !== 1)
      $fatal(1, "cover=%0d fail=%0d/%0d/%0d/%0d", cover_and,
             fail_and, fail_or, fail_int, fail_bad);
    $display("PASS");
    $finish;
  end
endmodule
