// IEEE 1800-2017/2023 23.11, 33.4.1: configured interface target list.
config cfg;
  design top;
  default liblist b work;
  instance top.ua liblist a work;
endconfig
module top;
  bus ua();
  bus ub1();
  bus ub2();
  initial begin
    #1;
    $display("DONE");
    $finish(0);
  end
  bind bus : ub1 probe #(.P($bits(data))) p();
endmodule
