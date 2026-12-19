class issue4156_unsafe_class;
  rand int value;
  rand int other;
endclass

module issue4156_inline_unsafe;
  initial begin
    issue4156_unsafe_class item;
    int x;
    int limit;
    item = new;
    item.value = 7;
    item.other = 9;
    x = 11;
    limit = 13;

    if (item.randomize() with { ++value < 1; } != 0)
      $display("FAILED class direct return");
    if (item.value != 7 || item.other != 9 || limit != 13)
      $display("FAILED class direct state value=%0d other=%0d limit=%0d", item.value, item.other, limit);

    if (item.randomize() with { $signed((limit += 1)) > 0; value == limit; } != 0)
      $display("FAILED class nested return");
    if (item.value != 7 || item.other != 9 || limit != 13)
      $display("FAILED class nested state value=%0d other=%0d limit=%0d", item.value, item.other, limit);

    if (item.randomize() with { value inside {[2:4]}; } != 1)
      $display("FAILED class legal return");
    if (!(item.value inside {[2:4]}))
      $display("FAILED class legal value=%0d", item.value);

    item.value = 7;
    item.other = 9;
    if (std::randomize(item) with { ++item.value < 1; } != 0)
      $display("FAILED rooted direct return");
    if (item.value != 7 || item.other != 9 || limit != 13)
      $display("FAILED rooted direct state value=%0d other=%0d limit=%0d", item.value, item.other, limit);

    if (std::randomize(item) with { $signed((limit += 1)) > 0; item.value == limit; } != 0)
      $display("FAILED rooted nested return");
    if (item.value != 7 || item.other != 9 || limit != 13)
      $display("FAILED rooted nested state value=%0d other=%0d limit=%0d", item.value, item.other, limit);

    if (std::randomize(item) with { item.value inside {[2:4]}; } != 1)
      $display("FAILED rooted legal return");
    if (!(item.value inside {[2:4]}))
      $display("FAILED rooted legal value=%0d", item.value);

    x = 11;
    limit = 13;
    if (std::randomize(x) with { ++x < 1; } != 0)
      $display("FAILED scope direct return");
    if (x != 11 || limit != 13)
      $display("FAILED scope direct state x=%0d limit=%0d", x, limit);

    if (std::randomize(x) with { $signed((limit += 1)) > 0; x == limit; } != 0)
      $display("FAILED scope nested return");
    if (x != 11 || limit != 13)
      $display("FAILED scope nested state x=%0d limit=%0d", x, limit);

    if (std::randomize(x) with { x inside {[2:4]}; } != 1)
      $display("FAILED scope legal return");
    if (!(x inside {[2:4]}))
      $display("FAILED scope legal x=%0d", x);

    $display("PASSED");
  end
endmodule
