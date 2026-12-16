// IEEE 1800-2017/2023 12.4, 12.6.3: a pattern-matching conditional expression
// may use an arbitrary expression as its subject, including a function call
// whose result is matched and whose side effects occur exactly once (#3478).
module issue3478_function_subject_matches;
  typedef union tagged { void Invalid; int Valid; } vint;

  int n;
  vint v;
  int r;

  function automatic vint f(vint a);
    n++;
    return a;
  endfunction

  initial begin
    v = tagged Valid 7;
    r = f(v) matches tagged Valid .x ? x : -1;
    $display("%0d %0d", r, n);
    if (r == 7 && n == 1)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule