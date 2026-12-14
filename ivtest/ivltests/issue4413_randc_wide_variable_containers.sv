// Issue #4413: the 64-bit randc history ceiling also covers the active
// integral elements of dynamic arrays, queues and associative arrays.
// IEEE 1800-2017/2023 18.4 treats each array element as randc and orders
// dynamic-array/queue resizing before element randomization; 18.4.2 permits
// the ceiling and 18.6.1/18.6.3 give the return value, value retention and
// post_randomize suppression. An empty or shrunk-away container has no leaf,
// and disabling every offending element makes the call legal.

`define CHECK(cond, what) \
  if (!(cond)) begin errors++; $display("FAILED %s", what); end

class wide_dyn;
  randc bit [64:0] a[];
  int posts = 0;
  function new();
    a = new[2];
    a[0] = 65'h0aaaaaaaaaaaaaaaa;
    a[1] = 65'h0bbbbbbbbbbbbbbbb;
  endfunction
  function bit kept();
    return a.size() == 2 && a[0] === 65'h0aaaaaaaaaaaaaaaa
        && a[1] === 65'h0bbbbbbbbbbbbbbbb;
  endfunction
  function void post_randomize();
    posts++;
  endfunction
endclass

class wide_que;
  randc bit [64:0] q[$];
  int posts = 0;
  function new();
    q.push_back(65'h0aaaaaaaaaaaaaaaa);
    q.push_back(65'h0bbbbbbbbbbbbbbbb);
  endfunction
  function bit kept();
    return q.size() == 2 && q[0] === 65'h0aaaaaaaaaaaaaaaa
        && q[1] === 65'h0bbbbbbbbbbbbbbbb;
  endfunction
  function void post_randomize();
    posts++;
  endfunction
endclass

class wide_assoc;
  randc bit [64:0] m[int];
  int posts = 0;
  function new();
    m[0] = 65'h0aaaaaaaaaaaaaaaa;
    m[1] = 65'h0bbbbbbbbbbbbbbbb;
  endfunction
  function bit kept();
    return m.size() == 2 && m[0] === 65'h0aaaaaaaaaaaaaaaa
        && m[1] === 65'h0bbbbbbbbbbbbbbbb;
  endfunction
  function void post_randomize();
    posts++;
  endfunction
endclass

class wide_grow;
  randc bit [64:0] a[];
  int posts = 0;
  constraint grow { a.size() == 1; }
  function bit kept();
    return a.size() == 0;
  endfunction
  function void post_randomize();
    posts++;
  endfunction
endclass

class wide_empty;
  randc bit [64:0] a[];
  int posts = 0;
  function new();
    a = new[0];
  endfunction
  function void post_randomize();
    posts++;
  endfunction
endclass

class wide_shrink;
  randc bit [64:0] a[];
  int posts = 0;
  constraint shrink { a.size() == 0; }
  function new();
    a = new[2];
    a[0] = 65'h0aaaaaaaaaaaaaaaa;
    a[1] = 65'h0bbbbbbbbbbbbbbbb;
  endfunction
  function void post_randomize();
    posts++;
  endfunction
endclass

module t;
  int errors = 0;

  initial begin
    wide_dyn d;
    wide_que q;
    wide_assoc m;
    wide_grow g;
    wide_empty e;
    wide_shrink s;
    int ok;

    // Phase A: populated unconstrained 65-bit dynamic array.
    d = new;
    ok = d.randomize();
    `CHECK(ok == 0, "phase A return 0");
    `CHECK(d.kept(), "phase A value kept");
    `CHECK(d.posts == 0, "phase A no post");

    // Phase B: populated unconstrained 65-bit queue.
    q = new;
    ok = q.randomize();
    `CHECK(ok == 0, "phase B return 0");
    `CHECK(q.kept(), "phase B value kept");
    `CHECK(q.posts == 0, "phase B no post");

    // Phase C: populated unconstrained 65-bit associative array.
    m = new;
    ok = m.randomize();
    `CHECK(ok == 0, "phase C return 0");
    `CHECK(m.kept(), "phase C value kept");
    `CHECK(m.posts == 0, "phase C no post");

    // Phase D: nil array that the size constraint grows to one element.
    g = new;
    ok = g.randomize();
    `CHECK(ok == 0, "phase D return 0");
    `CHECK(g.kept(), "phase D stays nil");
    `CHECK(g.posts == 0, "phase D no post");

    // Phase E: an empty 65-bit array has no leaf and randomizes.
    e = new;
    ok = e.randomize();
    `CHECK(ok == 1, "phase E return 1");
    `CHECK(e.posts == 1, "phase E post");

    // Phase F: a shrink to zero removes every offending element.
    s = new;
    ok = s.randomize();
    `CHECK(ok == 1, "phase F return 1");
    `CHECK(s.a.size() == 0, "phase F shrunk to zero");
    `CHECK(s.posts == 1, "phase F post");

    // Phase G: disabling every wide element makes the call legal.
    d = new;
    d.a[0].rand_mode(0);
    d.a[1].rand_mode(0);
    ok = d.randomize();
    `CHECK(ok == 1, "phase G return 1");
    `CHECK(d.kept(), "phase G value kept");
    `CHECK(d.posts == 1, "phase G post");

    if (errors != 0) $fatal(1, "FAILED: %0d checks", errors);
    $display("PASSED");
  end
endmodule
