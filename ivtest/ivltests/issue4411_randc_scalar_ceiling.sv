// Issue #4411: a selected scalar randc leaf above the 64-bit ceiling must
// fail randomize() at runtime, keep the value, and skip post_randomize.
// IEEE 1800-2017/2023 18.4.2 permits the width ceiling; 18.6.1/18.6.3 give
// the return value and value retention. Inactive or explicitly omitted wide
// leaves must not trigger the check, a removed handle-array child must not
// either, and a constrained 64-bit two-value randc must still cycle.

class wide_leaf;
  randc bit [64:0] wide;
  bit [64:0] start;
  int sentinel = 7;
  int posts = 0;
  function new();
    wide = 65'h0aaaaaaaaaaaaaaaa;
    start = wide;
  endfunction
  function bit kept();
    return wide === start;
  endfunction
  function void post_randomize();
    posts++;
    sentinel = 99;
  endfunction
endclass

class holder;
  rand wide_leaf leaf;
  function new();
    leaf = new;
  endfunction
endclass

class dyn_holder;
  rand wide_leaf kids[];
  bit remove_all;
  constraint c {
    if (remove_all) kids.size() == 0;
    else kids.size() == 1;
  }
  function new(bit remove);
    remove_all = remove;
    kids = new[1];
    kids[0] = new;
  endfunction
endclass

class optional_wide;
  randc bit [64:0] wide;
  rand int other;
  function new();
    wide = 65'h0bbbbbbbbbbbbbbbb;
    other = 5;
  endfunction
endclass

class cyc64;
  randc bit [63:0] value;
  constraint c { value inside {64'd1, 64'd2}; }
endclass

`define CHECK(cond, what) \
  if (!(cond)) begin errors++; $display("FAILED %s", what); end

module t;
  int errors = 0;


  initial begin
    wide_leaf w;
    holder h;
    dyn_holder d;
    optional_wide o;
    cyc64 c;
    int ok;
    int seen;
    int i;

    // Phase A: direct, unconstrained 65-bit randc.
    w = new;
    ok = w.randomize();
    `CHECK(ok == 0, "phase A return 0");
    `CHECK(w.kept(), "phase A value kept");
    `CHECK(w.posts == 0 && w.sentinel == 7, "phase A no post");

    // Phase B: the same leaf through a rand child object.
    h = new;
    ok = h.randomize();
    `CHECK(ok == 0, "phase B return 0");
    `CHECK(h.leaf.kept(), "phase B child value kept");
    `CHECK(h.leaf.posts == 0, "phase B child no post");

    // Phase C: an inactive wide property does not block the call.
    w = new;
    w.wide.rand_mode(0);
    ok = w.randomize();
    `CHECK(ok == 1, "phase C inactive return 1");
    `CHECK(w.posts == 1, "phase C inactive post ran");

    // Phase C2: an explicitly omitted wide property does not block it.
    o = new;
    ok = o.randomize(other);
    `CHECK(ok == 1, "phase C2 omitted return 1");

    // Phase D: a child the size constraint removed is not part of the call.
    d = new(1);
    ok = d.randomize();
    `CHECK(ok == 1, "phase D removed return 1");
    `CHECK(d.kids.size() == 0, "phase D removed size");

    // Phase D2: a retained child makes the call fail.
    d = new(0);
    ok = d.randomize();
    `CHECK(ok == 0, "phase D2 retained return 0");
    `CHECK(d.kids.size() == 1, "phase D2 retained size");
    `CHECK(d.kids[0].kept(), "phase D2 retained value kept");

    // Phase E: a constrained 64-bit two-value randc still cycles.
    c = new;
    seen = 0;
    for (i = 0; i < 4; i++) begin
      ok = c.randomize();
      `CHECK(ok == 1, "phase E return 1");
      `CHECK(c.value == 64'd1 || c.value == 64'd2, "phase E legal value");
      seen |= (c.value == 64'd1) ? 1 : 2;
    end
    `CHECK(seen == 3, "phase E both values");

    if (errors != 0) $fatal(1, "FAILED: %0d checks", errors);
    $display("PASSED");
  end
endmodule
