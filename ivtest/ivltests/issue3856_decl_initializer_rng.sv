// IEEE 1800-2017/2023 18.14.1: static declaration initializers draw from
// the initialization RNG of their owning instance. The generated wrapper
// thread is not a process and must not consume an implicit seed when it
// starts. Object construction and direct $urandom draws in separate
// declaration-initializer scopes must therefore consume one owner RNG
// stream, matching a reference instance with the same source static
// process prefix and direct initialization $urandom draws.
class issue3856_item;
  function new();
  endfunction
endclass

module issue3856_target;
  issue3856_item a = new;
  int unsigned proc_words[0:1];

  // A second declaration-initializer wrapper body in the function scope.
  function static issue3856_item holder();
    static issue3856_item b = new;
    return b;
  endfunction

  // Real static processes consume the same owner initialization RNG prefix
  // in the reference instance.
  initial proc_words[0] = $urandom;
  initial proc_words[1] = $urandom;
endmodule

module issue3856_ref;
  // Both direct $urandom draws are in one wrapper body.
  int unsigned w0 = $urandom;
  int unsigned w1 = $urandom;
  int unsigned proc_words[0:1];

  initial proc_words[0] = $urandom;
  initial proc_words[1] = $urandom;
endmodule

module issue3856_decl_initializer_rng;
  issue3856_target target();
  issue3856_ref ref_inst();

  initial begin
    issue3856_item r0, r1;
    string sa, sb, sr0, sr1;
    #1;
    if (target.proc_words[0] !== ref_inst.proc_words[0]
        || target.proc_words[1] !== ref_inst.proc_words[1])
      $fatal(1, "static process RNG prefix differs");
    r0 = new;
    r1 = new;
    r0.srandom(ref_inst.w0);
    r1.srandom(ref_inst.w1);
    sa = target.a.get_randstate();
    sb = target.holder().get_randstate();
    sr0 = r0.get_randstate();
    sr1 = r1.get_randstate();
    if (sa === sb || sr0 === sr1)
      $fatal(1, "reference or target states did not advance");
    // Compare unordered: the two wrapper bodies have no required order.
    if (!((sa === sr0 && sb === sr1) || (sa === sr1 && sb === sr0)))
      $fatal(1, "declaration initializer RNG mismatch w=%08x,%08x sa=%s sb=%s sr0=%s sr1=%s",
             ref_inst.w0, ref_inst.w1, sa, sb, sr0, sr1);
    $display("PASSED");
    $finish;
  end
endmodule
