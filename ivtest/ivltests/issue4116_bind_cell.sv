// IEEE 1800-2017/2023 23.11, 33.4.1.5: a bind directive's configuration
// mapping selects its inserted cell, while parameter expressions still
// evaluate in the target instance scope.
config cfg;
  design top;
  default liblist b work;
  instance top.i liblist a;
endconfig

module top;
  leaf i();
  initial begin
    #1;
    $display("PASSED");
    $finish(0);
  end
  bind i helper #(.P(X)) injected();
endmodule
