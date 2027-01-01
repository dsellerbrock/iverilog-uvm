// IEEE 1800-2017/2023 23.11, 33.4.1: a configured bind target scope
// selects the exact target definition and binds designwide to it.
config cfg;
  design top;
  default liblist b work;
  instance top.ua liblist a work;
endconfig
module top;
  bus ua();
  bus ub();
  initial begin
    #1;
    $display("DONE");
    $finish(0);
  end
  bind bus probe #(.P($bits(data))) p();
endmodule
