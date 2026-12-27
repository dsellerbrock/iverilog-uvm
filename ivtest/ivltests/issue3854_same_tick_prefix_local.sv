// IEEE 1800-2017/2023 16.7, 16.10, F.5.4: a local assigned on a deterministic
// prefix is visible to same-tick and zero-inclusive continuations.
module top;
  logic clk = 0, start_g = 0, start_b = 0, start_r = 0;
  logic a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
  int data = 3, expected = 3;
  int cover_and = 0, cover_or = 0, cover_int = 0, cover_r = 0;
  int fail_g = 0, fail_b = 0, fail_or = 0, fail_int = 0, fail_r = 0;
  always #5 clk = ~clk;

  property body_and;
    int x;
    (a, x = data) ##0
      ((b && (x == expected)) ##1 e and (c && (x == expected)) ##1 f)
      ##1 d;
  endproperty
  property body_or;
    int x;
    (a, x = data) ##0
      ((b && (x == expected)) ##1 e or (c && (x == expected)) ##1 f)
      ##1 d;
  endproperty
  property body_int;
    int x;
    (a, x = data) ##0
      ((b && (x == expected)) ##1 e intersect
       (c && (x == expected)) ##1 f) ##1 d;
  endproperty
  property body_range;
    int x;
    (a, x = data) ##[0:1] (b && (x == expected)) ##1 d;
  endproperty
  property p_good;
    int x;
    start_g |-> ((a, x = data) ##0
      ((b && (x == expected)) ##1 e and (c && (x == expected)) ##1 f)
      ##1 d);
  endproperty
  property p_bad;
    int x;
    start_b |-> ((a, x = data) ##0
      ((b && (x == 0)) ##1 e and (c && (x == 0)) ##1 f) ##1 d);
  endproperty
  property p_or;
    int x;
    start_g |-> ((a, x = data) ##0
      ((b && (x == expected)) ##1 e or (c && (x == expected)) ##1 f)
      ##1 d);
  endproperty
  property p_int;
    int x;
    start_g |-> ((a, x = data) ##0
      ((b && (x == expected)) ##1 e intersect
       (c && (x == expected)) ##1 f) ##1 d);
  endproperty
  property p_range;
    int x;
    start_r |-> ((a, x = data) ##[0:1] (b && (x == expected)) ##1 d);
  endproperty

  c_and: cover property (@(posedge clk) body_and) cover_and++;
  c_or: cover property (@(posedge clk) body_or) cover_or++;
  c_int: cover property (@(posedge clk) body_int) cover_int++;
  c_r: cover property (@(posedge clk) body_range) cover_r++;
  a_g: assert property (@(posedge clk) p_good) ; else fail_g++;
  a_b: assert property (@(posedge clk) p_bad) ; else fail_b++;
  a_or: assert property (@(posedge clk) p_or) ; else fail_or++;
  a_int: assert property (@(posedge clk) p_int) ; else fail_int++;
  a_r: assert property (@(posedge clk) p_range) ; else fail_r++;

  initial begin
    @(negedge clk); start_g = 1; start_b = 1; a = 1; b = 1; c = 1;
    @(negedge clk); start_g = 0; start_b = 0; a = 0; b = 0; c = 0;
    e = 1; f = 1;
    @(negedge clk); e = 0; f = 0; d = 1;
    @(negedge clk); d = 0;
    #1;
    if (cover_and !== 1 || cover_or !== 1 || cover_int !== 1
        || fail_g !== 0 || fail_b !== 1 || fail_or !== 0 || fail_int !== 0)
      $fatal(1, "covers=%0d/%0d/%0d fail=%0d/%0d/%0d/%0d",
             cover_and, cover_or, cover_int,
             fail_g, fail_b, fail_or, fail_int);

    // The zero-delay branch is false at the prefix tick.  The delayed branch
    // must still read the captured data value after data changes.
    @(negedge clk); start_r = 1; a = 1; b = 0; data = 3;
    @(negedge clk); start_r = 0; a = 0; b = 1; data = 9;
    @(negedge clk); b = 0; d = 1;
    @(negedge clk); d = 0; #1;
    if (cover_r !== 1 || fail_r !== 0)
      $fatal(1, "range cover=%0d fail=%0d", cover_r, fail_r);
    $display("PASS");
    $finish;
  end
endmodule
