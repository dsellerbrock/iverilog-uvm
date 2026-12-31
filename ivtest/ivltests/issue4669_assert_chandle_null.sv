module issue4669_assert_chandle_null;
  chandle h;
  process p;
  initial begin
    assert (h != null) else $display("null");
    assert (h !== null) else $display("chandle-bangnull");
    assert (p != null) else $display("process-null");
    assert (p !== null) else $display("process-bangnull");
    $display("PASSED");
  end
endmodule
