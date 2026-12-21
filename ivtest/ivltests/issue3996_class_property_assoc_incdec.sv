`timescale 1ns/1ps
module issue3996_class_property_assoc_incdec_test;
  class Key;
    int id;
    function new(int i); id = i; endfunction
  endclass
  class C;
    C next;
    int pm[string] = '{default: 7};
    int im[int];
    int cm[Key];
    real rm[int];
    real rcm[Key];
    function int bump_this(string k); return pm[k]++; endfunction
    function int bump_chain(string k); return next.pm[k]++; endfunction
  endclass
  C a, b, other;
  C handles [0:1];
  Key k1, k2;
  int x, y, idx_calls = 0, key_calls = 0;
  real r;
  function int pick_idx(); idx_calls++; return 1; endfunction
  function string pick_key(); key_calls++; return "a"; endfunction
  initial begin
    a = new; b = new; other = new;
    a.next = b; b.next = a;
    handles[0] = other; handles[1] = b;
    k1 = new(1); k2 = new(2);
    b.pm["a"] = 4; b.pm["z"] = 8;
    b.im[2] = 10; b.im[-1] = 3;
    b.cm[k1] = 20; b.cm[k2] = 30;
    b.rm[3] = 2.5; b.rcm[k1] = 5.5;

    x = a.next.pm["a"]++;
    if (x !== 4 || b.pm["a"] !== 5) begin $display("FAIL A x=%0d pm=%0d", x, b.pm["a"]); $finish; end
    x = ++a.next.pm["a"];
    if (x !== 6 || b.pm["a"] !== 6) begin $display("FAIL B x=%0d pm=%0d", x, b.pm["a"]); $finish; end
    x = a.next.im[2]--;
    if (x !== 10 || b.im[2] !== 9) begin $display("FAIL C x=%0d im=%0d", x, b.im[2]); $finish; end
    x = ++a.next.im[-1];
    if (x !== 4 || b.im[-1] !== 4) begin $display("FAIL D x=%0d im=%0d", x, b.im[-1]); $finish; end
    x = a.next.cm[k1]++;
    if (x !== 20 || b.cm[k1] !== 21 || b.cm[k2] !== 30) begin $display("FAIL E x=%0d c1=%0d c2=%0d", x, b.cm[k1], b.cm[k2]); $finish; end
    x = --b.cm[k2];
    if (x !== 29 || b.cm[k2] !== 29) begin $display("FAIL F x=%0d c2=%0d", x, b.cm[k2]); $finish; end
    r = a.next.rm[3]++;
    if (r != 2.5 || b.rm[3] != 3.5) begin $display("FAIL G r=%0.1f rm=%0.1f", r, b.rm[3]); $finish; end
    r = --b.rm[3];
    if (r != 2.5 || b.rm[3] != 2.5) begin $display("FAIL H r=%0.1f rm=%0.1f", r, b.rm[3]); $finish; end
    r = ++a.next.rcm[k1];
    if (r != 6.5 || b.rcm[k1] != 6.5) begin $display("FAIL I r=%0.1f rcm=%0.1f", r, b.rcm[k1]); $finish; end
    r = b.rcm[k1]--;
    if (r != 6.5 || b.rcm[k1] != 5.5) begin $display("FAIL J r=%0.1f rcm=%0.1f", r, b.rcm[k1]); $finish; end
    x = b.bump_this("z");
    if (x !== 8 || b.pm["z"] !== 9) begin $display("FAIL K x=%0d z=%0d", x, b.pm["z"]); $finish; end
    x = b.bump_chain("a");
    if (x !== 7 || a.pm["a"] !== 8) begin $display("FAIL L x=%0d a=%0d", x, a.pm["a"]); $finish; end
    x = a.next.pm["missing"]++;
    if (x !== 7 || b.pm["missing"] !== 8 || !b.pm.exists("missing") ||
        b.pm["missing2"] !== 7 || b.pm.exists("missing2")) begin
      $display("FAIL M x=%0d m=%0d m2=%0d", x, b.pm["missing"], b.pm["missing2"]);
      $finish;
    end
    x = handles[pick_idx()].pm[pick_key()]++;
    if (x !== 6 || b.pm["a"] !== 7 || idx_calls !== 1 || key_calls !== 1 ||
        other.pm.exists("a") || other.pm["a"] !== 7) begin
      $display("FAIL N x=%0d a=%0d i=%0d k=%0d", x, b.pm["a"], idx_calls, key_calls);
      $finish;
    end
    $display("PASSED");
    $finish;
  end
endmodule
