class C;
  shortreal sr;
  function bit do_randomize();
    return randomize(sr);
  endfunction
endclass
module tb;
  C c;
  initial begin c = new; void'(c.do_randomize()); end
endmodule
