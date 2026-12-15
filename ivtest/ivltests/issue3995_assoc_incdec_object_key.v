// IEEE 1800-2017/2023 11.4.2: ++/-- on an associative-array element
// with a class or unpacked-struct key. The key is evaluated once and
// the element is read, updated and stored.
class K;
  int id;
  function new(int i);
    id = i;
  endfunction
endclass

typedef struct {
  logic [31:0] a;
  int b;
} S;

module tb;
  int m[K];
  real rm[K];
  int sm[S];
  K k1, k2, kn;
  S s1, s2, sx;
  int v;
  real rv;
  int key_calls;

  function K get_k1();
    key_calls++;
    return k1;
  endfunction

  initial begin
    k1 = new(1);
    k2 = new(1);
    kn = null;
    s1 = '{a: 1, b: 2};
    s2 = '{a: 1, b: 2};
    sx = '{a: 32'bx, b: 2};

    // Integral postfix with a side-effecting class key.
    m[k1] = 5;
    key_calls = 0;
    v = m[get_k1()]++;
    if (v !== 5) $display("FAILED: postfix yield %0d", v);
    if (m[k1] !== 6) $display("FAILED: postfix store %0d", m[k1]);
    if (key_calls !== 1) $display("FAILED: postfix key calls %0d", key_calls);

    // Distinct class handles are distinct keys.
    m[k2] = 10;
    if (m[k1] !== 6) $display("FAILED: k1 changed by k2");
    if (m[k2] !== 10) $display("FAILED: k2 value %0d", m[k2]);

    // A null class handle is a valid key.
    m[kn] = 7;
    v = m[kn]++;
    if (v !== 7) $display("FAILED: null postfix yield %0d", v);
    if (m[kn] !== 8) $display("FAILED: null postfix store %0d", m[kn]);

    // Real prefix with a side-effecting class key.
    rm[k1] = 1.5;
    key_calls = 0;
    rv = ++rm[get_k1()];
    if (rv != 2.5) $display("FAILED: real prefix yield %0f", rv);
    if (rm[k1] != 2.5) $display("FAILED: real prefix store %0f", rm[k1]);
    if (key_calls != 1) $display("FAILED: real key calls %0d", key_calls);

    // Equal struct contents name one entry.
    sm[s1] = 20;
    v = sm[s2]++;
    if (v !== 20) $display("FAILED: struct postfix yield %0d", v);
    if (sm[s1] !== 21) $display("FAILED: struct postfix store %0d", sm[s1]);
    if (sm.num() !== 1) $display("FAILED: struct entry count %0d", sm.num());

    // An X-bearing struct key must not insert an entry.
    sm[sx] = 99;
    if (sm.num() !== 1) $display("FAILED: invalid key inserted %0d", sm.num());
    if (sm[s1] !== 21) $display("FAILED: invalid key changed value %0d", sm[s1]);

    $display("PASSED");
  end
endmodule
