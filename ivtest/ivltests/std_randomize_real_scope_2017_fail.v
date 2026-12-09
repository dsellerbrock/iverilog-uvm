// IEEE 1800-2017 18.4/18.12: std::randomize() accepts only integral
// destinations, so a real destination must be rejected in that edition.
// IEEE 1800-2023 permits it and is covered by std_randomize_real_scope.

module test;

  real r;

  initial begin
    void'(std::randomize(r));
    $display("PASSED");
  end

endmodule
