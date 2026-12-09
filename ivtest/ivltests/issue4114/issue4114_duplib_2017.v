// Issue #4114 (part 1/4 of #3421), IEEE 1800-2017/2023 33.3.1/33.4.1:
// library b declares the cell bus twice, so a config that selects b.bus
// must still report the settled duplicate-definition error.
module top;
   bus i8();
   bus i16();
endmodule

config cfg;
   design top;
   instance top.i8 use a.bus;
   instance top.i16 use b.bus;
endconfig
