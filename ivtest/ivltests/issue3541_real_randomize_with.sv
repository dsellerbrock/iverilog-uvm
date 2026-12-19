// IEEE 1800-2023 18.4/18.12: std::randomize() may randomize real
// destinations, including with a with-clause constraining the value.
module issue3541_real_randomize_with;
  real v, u;
  int result, i;
  int failures = 0;

  initial begin
    result = std::randomize(v) with { v inside {[1.0:2.0]}; };
    if (!result || !(v >= 1.0 && v <= 2.0)) failures++;

    repeat (8) begin
      void'(std::randomize(u) with { u >= 10.0; u <= 20.0; });
      if (!(u >= 10.0 && u <= 20.0 && u == u)) failures++;
    end

    void'(std::randomize(v, i) with { v > 1.5; v < 2.5; i == 7; });
    if (!(v > 1.5 && v < 2.5 && i == 7)) failures++;

    if (failures == 0)
      $display("PASSED");
    else
      $display("FAILED %0d", failures);
    $finish;
  end
endmodule
