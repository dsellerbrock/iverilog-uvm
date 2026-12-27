// IEEE 1800-2017/2023 11.4.11, 12.6.3 and 7.4: a pattern-matching
// conditional with a fixed unpacked array result evaluates its subject and
// guard once, selects the matching array, and merges matching elements with
// Table 7-1 defaults under an ambiguous guard.
module issue3895_fixed_unpacked_array_match;
  typedef union tagged { void Invalid; int Valid; } value_t;
  typedef integer pair_t [2];

  value_t v;
  pair_t a, b, d;
  int calls = 0;
  int guards = 0;

  function automatic value_t f(input value_t x);
    calls++;
    return x;
  endfunction

  function automatic logic guard(input int x);
    guards++;
    return x == 1;
  endfunction

  function automatic logic ambiguous_guard(input int x);
    guards++;
    return 1'bx;
  endfunction

  initial begin
    a = '{1, 2};
    b = '{1, 3};

    // True guard selects a, evaluating the subject and guard once.
    v = tagged Valid 1;
    d = f(v) matches tagged Valid .x &&& guard(x) ? a : b;
    if (d[0] !== 1 || d[1] !== 2 || calls != 1 || guards != 1)
      $fatal(1, "true d=%0d,%0d calls=%0d guards=%0d",
             d[0], d[1], calls, guards);

    // A tag miss selects b and does not evaluate the guard.
    v = tagged Invalid;
    calls = 0;
    guards = 0;
    d = f(v) matches tagged Valid .x &&& guard(x) ? a : b;
    if (d[0] !== 1 || d[1] !== 3 || calls != 1 || guards != 0)
      $fatal(1, "miss d=%0d,%0d calls=%0d guards=%0d",
             d[0], d[1], calls, guards);

    // An X guard keeps matching elements and uses all-X on mismatch.
    v = tagged Valid 1;
    calls = 0;
    guards = 0;
    d = f(v) matches tagged Valid .x &&& ambiguous_guard(x) ? a : b;
    if (d[0] !== 1 || d[1] !== 32'bx || calls != 1 || guards != 1)
      $fatal(1, "ambiguous d=%0d,%b calls=%0d guards=%0d",
             d[0], d[1], calls, guards);

    $display("PASSED");
    $finish;
  end
endmodule
