// IEEE 1800-2017/2023 39.3.2: a source range is optional metadata. If a
// line continuation, `line remap or reversed position prevents a valid range,
// the assertion must still compile and run and its range becomes undefined.
module issue4544_assertion_range_fallback;
  logic x = 1;

  initial begin
    assert #0 (x) $display("continued \
ok");
    begin
      lbl:
`line 1 "t.sv" 0
      assert #0 (x) $display("reversed ok");
    end
    assert (x)
`line 1 "inc.svh" 0
      $display("included ok");

    #1;
    $display("PASSED");
    $finish(0);
  end
endmodule
