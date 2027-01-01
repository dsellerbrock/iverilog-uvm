// IEEE 1800-2017/2023 23.11: an instance-only bind resolves its written
// path in the actual elaborated, configured hierarchy.
config cfg;
  design top;
  default liblist a work;
  instance top.u liblist b work;
endconfig
module top;
  wrapper u();
  initial begin
    #1;
    $display("DONE");
    $finish(0);
  end
  bind top.u.i probe p();
endmodule
