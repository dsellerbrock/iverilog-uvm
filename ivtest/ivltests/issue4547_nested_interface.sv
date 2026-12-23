// IEEE 1800-2017/2023 23.9: a nested interface hides a library cell of the
// same name for both the instance and its virtual interface type.
config cfg;
  design top;
  default liblist b work;
endconfig

module top;
  interface bus;
    logic [31:0] d;
  endinterface
  bus i();
  virtual bus v;
  initial begin
    v = i;
    if ($bits(i.d) != 32 || $bits(v.d) != 32)
      $fatal(1, "nested width %0d %0d", $bits(i.d), $bits(v.d));
    $display("PASSED");
    $finish(0);
  end
endmodule
