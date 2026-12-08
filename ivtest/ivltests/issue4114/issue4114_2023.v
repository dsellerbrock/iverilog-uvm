// Issue #4114 (part 1/4 of #3421), IEEE 1800-2017/2023 25.3, 33.2.1,
// 33.3.1 and 33.4.1: two libraries each declare an interface named
// bus; the lexer classifies the second declaration and the config's
// a.bus/b.bus cell spellings as TYPE_IDENTIFIER. Explicit instance
// rules bind each instance to its library; assert both widths.
module top;
   bus i8();
   bus i16();
   initial begin
      #1;
      if ($bits(i8.w) !== 8 || $bits(i16.w) !== 16)
	$display("FAILED: widths %0d %0d", $bits(i8.w), $bits(i16.w));
      else
	$display("PASSED");
   end
endmodule

config cfg;
   design top;
   instance top.i8 use a.bus;
   instance top.i16 use b.bus;
endconfig
