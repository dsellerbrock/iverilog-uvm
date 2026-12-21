// IEEE 1800-2017/2023 11.4.11: evaluate a procedural fixed-array
// conditional predicate exactly once, including when the predicate is
// ambiguous (X/Z) and for non-blocking assignment, repeated 0/1/Z
// evaluations, a 2-D destination, and always_comb sensitivity.
module issue3833_procedural_array_conditional_once;
  int A[0:1] = '{1, 5};
  int B[0:1] = '{1, 7};
  int D[0:1];
  int calls;
  logic ret_val;

  function automatic logic pred();
    calls = calls + 1;
    if (calls == 1) return 1'bx;
    return 1'b1;
  endfunction

  function automatic logic pred_ctl();
    calls = calls + 1;
    return ret_val;
  endfunction

  int A2[0:1][0:1] = '{'{1, 2}, '{3, 4}};
  int B2[0:1][0:1] = '{'{1, 9}, '{8, 4}};
  int D2[0:1][0:1];

  logic ac_trigger = 1'b0;
  int ac_calls = 0;
  int ACA[0:1] = '{1, 5};
  int ACB[0:1] = '{1, 7};
  int ACD[0:1];

  function automatic logic ac_pred();
    ac_calls = ac_calls + 1;
    return ac_trigger;
  endfunction

  always_comb ACD = ac_pred() ? ACA : ACB;

  initial begin
    calls = 0;
    D = pred() ? A : B;
    if (calls != 1 || D[0] !== 1 || D[1] !== 0)
      $fatal(1, "equal-bound X selection: calls=%0d D=%0d,%0d",
             calls, D[0], D[1]);

    D[0] = 99;
    D[1] = 88;
    calls = 0;
    D <= pred() ? A : B;
    if (calls != 1 || D[0] !== 99 || D[1] !== 88)
      $fatal(1, "NBA visibility: calls=%0d D=%0d,%0d",
             calls, D[0], D[1]);
    #1;
    if (D[0] !== 1 || D[1] !== 0)
      $fatal(1, "NBA X selection: D=%0d,%0d", D[0], D[1]);

    calls = 0;
    ret_val = 1'b0;
    D = pred_ctl() ? A : B;
    if (calls != 1 || D[0] !== 1 || D[1] !== 7)
      $fatal(1, "zero selection: calls=%0d D=%0d,%0d",
             calls, D[0], D[1]);

    ret_val = 1'b1;
    D = pred_ctl() ? A : B;
    if (calls != 2 || D[0] !== 1 || D[1] !== 5)
      $fatal(1, "one selection: calls=%0d D=%0d,%0d",
             calls, D[0], D[1]);

    ret_val = 1'bz;
    D = pred_ctl() ? A : B;
    if (calls != 3 || D[0] !== 1 || D[1] !== 0)
      $fatal(1, "Z selection: calls=%0d D=%0d,%0d",
             calls, D[0], D[1]);

    calls = 0;
    D2 = pred() ? A2 : B2;
    if (calls != 1 || D2[0][0] !== 1 || D2[0][1] !== 0
        || D2[1][0] !== 0 || D2[1][1] !== 4)
      $fatal(1, "2-D X selection: calls=%0d D2=%0d,%0d,%0d,%0d",
             calls, D2[0][0], D2[0][1], D2[1][0], D2[1][1]);

    calls = 0;
    D2 = pred() ? A2 : B2;
    if (calls != 1 || D2[0][0] !== 1 || D2[0][1] !== 0
        || D2[1][0] !== 0 || D2[1][1] !== 4)
      $fatal(1, "2-D second evaluation: calls=%0d D2=%0d,%0d,%0d,%0d",
             calls, D2[0][0], D2[0][1], D2[1][0], D2[1][1]);

    calls = 0;
    ret_val = 1'b0;
    D2 = pred_ctl() ? A2 : B2;
    if (calls != 1 || D2[0][0] !== 1 || D2[0][1] !== 9
        || D2[1][0] !== 8 || D2[1][1] !== 4)
      $fatal(1, "2-D false selection: calls=%0d D2=%0d,%0d,%0d,%0d",
             calls, D2[0][0], D2[0][1], D2[1][0], D2[1][1]);

    #10;
    $display("PASSED");
    $finish(0);
  end

  initial begin
    #1;
    if (ac_calls != 1 || ACD[0] !== 1 || ACD[1] !== 7)
      $fatal(1, "always_comb initial trigger: calls=%0d ACD=%0d,%0d",
             ac_calls, ACD[0], ACD[1]);

    ac_trigger = 1'b1;
    #1;
    if (ac_calls != 2 || ACD[0] !== 1 || ACD[1] !== 5)
      $fatal(1, "always_comb true trigger: calls=%0d ACD=%0d,%0d",
             ac_calls, ACD[0], ACD[1]);

    ac_trigger = 1'bx;
    #1;
    if (ac_calls != 3 || ACD[0] !== 1 || ACD[1] !== 0)
      $fatal(1, "always_comb X trigger: calls=%0d ACD=%0d,%0d",
             ac_calls, ACD[0], ACD[1]);
  end
endmodule
