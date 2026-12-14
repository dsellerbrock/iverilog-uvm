// IEEE 1800-2017/2023 12.4, 12.6.3 and 11.4.11: the clauses of a conditional
// expression's predicate may include a pattern match after a plain expression
// clause, and a pattern's bindings remain in scope for the clauses that follow
// and for the consequent (#4334).
module issue4334_ternary_matches_chain;
  typedef union tagged { void Invalid; int Valid; } v_t;

  v_t v;
  bit y;
  int r, r2, r3, r4;

  initial begin
    v = tagged Valid(5);
    y = 1;
    r  = y &&& v matches tagged Valid .n &&& n > 3 ? n : -1;
    r2 = y &&& v matches tagged Valid .n &&& n matches .value ? value : -1;
    r3 = y &&& v matches tagged Invalid ? 7 : -1;
    y = 0;
    r4 = y &&& v matches tagged Valid .n ? n : -1;
    $display("r=%0d r2=%0d r3=%0d r4=%0d", r, r2, r3, r4);
    if (r == 5 && r2 == 5 && r3 == -1 && r4 == -1)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
