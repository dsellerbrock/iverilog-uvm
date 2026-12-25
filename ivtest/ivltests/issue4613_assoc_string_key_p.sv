// Issue #4613: %p must quote and escape non-identifier string keys of
// top-level associative arrays, while integral keys stay bare.
module issue4613_assoc_string_key_p;
  string a[string];
  int ai[string];
  int an[int];
  int neg[int];

  initial begin
    a["k\"1"] = "v";
    a["a b"] = "w";
    a["simple"] = "x";
    a[""] = "empty";
    a["123"] = "num";
    ai["k\"1"] = 1;
    ai["a b"] = 2;
    ai["simple"] = 3;
    an[2] = 4;
    neg[-3] = 5;
    $display("A %p", a);
    $display("AI %p", ai);
    $display("AN %p", an);
    $display("NEG %p", neg);
    $display("DONE");
  end
endmodule
