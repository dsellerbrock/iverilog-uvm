// Issue #4412: the 64-bit selected-leaf randc ceiling also applies to packed
// integral elements of fixed unpacked arrays (including [1]) and to randc
// members of a rand unpacked struct. IEEE 1800-2017/2023 18.4 treats every
// fixed-array element as randc and a rand unpacked struct as random in its
// members; 18.4.2 permits the ceiling and 18.6.1/18.6.3 give the return
// value, value retention and post_randomize suppression. Disabling every
// offending element or member must let the call succeed.

`define CHECK(cond, what) \
  if (!(cond)) begin errors++; $display("FAILED %s", what); end

class wide_fixed_one;
  randc bit [64:0] a[1];
  bit [64:0] start;
  int posts = 0;
  function new();
    a[0] = 65'h0aaaaaaaaaaaaaaaa;
    start = a[0];
  endfunction
  function bit kept();
    return a[0] === start;
  endfunction
  function void post_randomize();
    posts++;
  endfunction
endclass

class wide_fixed_two;
  randc bit [64:0] b[2];
  int posts = 0;
  function new();
    b[0] = 65'h0aaaaaaaaaaaaaaaa;
    b[1] = 65'h0bbbbbbbbbbbbbbbb;
  endfunction
  function bit kept();
    return b[0] === 65'h0aaaaaaaaaaaaaaaa
        && b[1] === 65'h0bbbbbbbbbbbbbbbb;
  endfunction
  function void post_randomize();
    posts++;
  endfunction
endclass

typedef struct {
  randc bit [64:0] m;
  bit [63:0] keep;
} wide_st_t;

class wide_struct;
  rand wide_st_t u;
  int posts = 0;
  function new();
    u.m = 65'h0aaaaaaaaaaaaaaaa;
    u.keep = 64'h5;
  endfunction
  function bit kept();
    return u.m === 65'h0aaaaaaaaaaaaaaaa && u.keep === 64'h5;
  endfunction
  function void post_randomize();
    posts++;
  endfunction
endclass

module t;
  int errors = 0;

  initial begin
    wide_fixed_one f1;
    wide_fixed_two f2;
    wide_struct s;
    int ok;

    // Phase A: a lone [1] fixed array of 65-bit randc leaves.
    f1 = new;
    ok = f1.randomize();
    `CHECK(ok == 0, "phase A return 0");
    `CHECK(f1.kept(), "phase A value kept");
    `CHECK(f1.posts == 0, "phase A no post");

    // Phase B: a [2] fixed array, every element wide.
    f2 = new;
    ok = f2.randomize();
    `CHECK(ok == 0, "phase B return 0");
    `CHECK(f2.kept(), "phase B value kept");
    `CHECK(f2.posts == 0, "phase B no post");

    // Phase C: a 65-bit randc member of a rand unpacked struct.
    s = new;
    ok = s.randomize();
    `CHECK(ok == 0, "phase C return 0");
    `CHECK(s.kept(), "phase C value kept");
    `CHECK(s.posts == 0, "phase C no post");

    // Phase D: every offending element or member disabled: success.
    f1 = new;
    f1.a.rand_mode(0);
    ok = f1.randomize();
    `CHECK(ok == 1, "phase D array [1] all off return 1");
    `CHECK(f1.posts == 1, "phase D array [1] all off post ran");

    f2 = new;
    f2.b[0].rand_mode(0);
    f2.b[1].rand_mode(0);
    ok = f2.randomize();
    `CHECK(ok == 1, "phase D array [2] all off return 1");

    s = new;
    s.u.m.rand_mode(0);
    ok = s.randomize();
    `CHECK(ok == 1, "phase D struct member off return 1");

    // Phase E: one enabled element or member is enough to reject, and the
    // rejected call still keeps values and skips post_randomize.
    f2 = new;
    f2.b[0].rand_mode(0);
    ok = f2.randomize();
    `CHECK(ok == 0, "phase E one array element on return 0");
    `CHECK(f2.kept(), "phase E one array element value kept");
    `CHECK(f2.posts == 0, "phase E one array element no post");

    f1 = new;
    f1.a[0].rand_mode(1);
    ok = f1.randomize();
    `CHECK(ok == 0, "phase E [1] element on return 0");
    `CHECK(f1.kept(), "phase E [1] element value kept");

    s = new;
    s.u.m.rand_mode(1);
    ok = s.randomize();
    `CHECK(ok == 0, "phase E struct member on return 0");
    `CHECK(s.kept(), "phase E struct member value kept");

    if (errors != 0) $fatal(1, "FAILED: %0d checks", errors);
    $display("PASSED");
  end
endmodule
