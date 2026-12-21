// IEEE 1800-2017/2023 11.4.1: a compound assignment evaluates each
// left-hand index expression only once. Nested associative-array leaves
// must preserve their key chain across the read-modify-write, including
// explicit and implicit class property receivers and plain-variable keys
// changed by the right-hand side.
module issue3997_nested_assoc_compound_key_once;
  class Key;
    int id;
    function new(int i); id = i; endfunction
  endclass

  class C;
    int nm[string][int];
    real rm[int][string];
    int km[Key][int];
    string trace;
    int key_calls;
    int rhs_calls;
    Key key;
    function new(); key = new(5); endfunction
    function string sk(string k);
      key_calls++; trace = {trace, "s"}; return k;
    endfunction
    function int ik(int k);
      key_calls++; trace = {trace, "i"}; return k;
    endfunction
    function Key ok();
      key_calls++; trace = {trace, "k"}; return key;
    endfunction
    function int crhs(int v);
      rhs_calls++; trace = {trace, "r"}; return v;
    endfunction
    function void do_inside();
      nm[sk("x")][ik(3)] += crhs(4);
      rm[ik(2)][sk("y")] *= 2.0;
    endfunction
  endclass

  int m[string][int];
  int t3[string][int][int];
  int mk_calls, mi_calls, rhs_calls;
  string trace;
  string kk;
  int kj;
  C c;

  function string okey();
    mk_calls++; trace = {trace, "1"}; return "a";
  endfunction
  function int ikey();
    mi_calls++; trace = {trace, "2"}; return 2;
  endfunction
  function int rvalue();
    rhs_calls++; trace = {trace, "r"}; return 5;
  endfunction
  function int mutate_keys();
    kk = "b"; kj = 3; return 9;
  endfunction
  function string tkey1();
    trace = {trace, "x"}; return "a";
  endfunction
  function int tkey2();
    trace = {trace, "y"}; return 1;
  endfunction
  function int tkey3();
    trace = {trace, "z"}; return 2;
  endfunction

  task check_int(string what, int got, int want);
    if (got !== want) begin
      $display("FAILED %s = %0d (want %0d)", what, got, want);
      $fatal(1);
    end
  endtask
  task check_real(string what, real got, real want);
    if (got != want) begin
      $display("FAILED %s = %g (want %g)", what, got, want);
      $fatal(1);
    end
  endtask
  task check_str(string what, string got, string want);
    if (got != want) begin
      $display("FAILED %s = %s (want %s)", what, got, want);
      $fatal(1);
    end
  endtask

  initial begin
    m["a"][2] = 5;
    m[okey()][ikey()] += rvalue();
    check_int("nested add", m["a"][2], 10);
    check_int("outer key calls", mk_calls, 1);
    check_int("inner key calls", mi_calls, 1);
    check_int("rhs calls", rhs_calls, 1);
    check_str("evaluation order", trace, "12r");

    kk = "a"; kj = 2;
    m[kk][kj] += mutate_keys();
    check_int("snapshot old key value", m["a"][2], 19);
    check_int("rhs-mutated key allocated", m.exists("b"), 0);

    c = new;
    c.nm["x"][3] = 10;
    c.nm[c.sk("x")][c.ik(3)] += c.crhs(2);
    check_int("class nested add", c.nm["x"][3], 12);
    check_int("class key calls", c.key_calls, 2);
    check_int("class rhs calls", c.rhs_calls, 1);
    check_str("class evaluation order", c.trace, "sir");

    c.rm[2]["y"] = 1.5;
    c.key_calls = 0; c.rhs_calls = 0; c.trace = "";
    c.do_inside();
    check_int("implicit this int", c.nm["x"][3], 16);
    check_real("implicit this real", c.rm[2]["y"], 3.0);
    check_int("implicit key calls", c.key_calls, 4);
    check_int("implicit rhs calls", c.rhs_calls, 1);
    check_str("implicit evaluation order", c.trace, "siris");

    c.km[c.key][1] = 20;
    c.key_calls = 0; c.rhs_calls = 0; c.trace = "";
    c.km[c.ok()][c.ik(1)] -= c.crhs(3);
    check_int("class key nested sub", c.km[c.key][1], 17);
    check_int("class key calls", c.key_calls, 2);
    check_int("class key rhs calls", c.rhs_calls, 1);
    check_str("class key evaluation order", c.trace, "kir");

    t3["a"][1][2] = 10;
    trace = "";
    t3[tkey1()][tkey2()][tkey3()] += rvalue();
    check_int("three-level nested add", t3["a"][1][2], 15);
    check_str("three-level evaluation order", trace, "xyzr");

    $display("PASSED");
  end
endmodule
