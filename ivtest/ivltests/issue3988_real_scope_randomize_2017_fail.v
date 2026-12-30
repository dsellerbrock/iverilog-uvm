// IEEE 1800-2017 18.4/18.12: constrained real scope randomization is 2023-only.
module issue3988_real_scope_randomize_2017_fail;
  real v;
  initial begin
    void'(std::randomize(v) with { v inside {[1.0:2.0]}; });
    $display("PASSED");
  end
endmodule
