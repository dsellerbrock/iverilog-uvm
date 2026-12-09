// IEEE 1800-2017/2023 9.2.3: a final procedure executes when simulation ends
// due to an explicit $finish. A $finish reached while a static variable
// initializer is running is such an end and must not silently skip the final
// procedures (issue #4321).

module issue4321_finish_in_static_init;

  function automatic int stop_now();
    $display("initializer before finish");
    $finish;
    return 1;
  endfunction

  function automatic int later();
    $display("FAIL: initializer continued after finish");
    return 2;
  endfunction

  int result = stop_now() + later();
  int sibling = later();

  initial $display("FAIL: initial procedure ran after finish");

  final begin
    $display("final ran");
    $display("PASSED");
  end

endmodule
