class C;
  randc shortreal sr;
endclass
module tb;
  C c;
  initial begin c = new; void'(c.randomize()); end
endmodule
