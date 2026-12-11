// IEEE 1800-2017/2023 19.3: a qualified block event must name a static
// class method. A non-static method needs an object receiver, so this
// declaration is rejected.
module issue4085_covergroup_block_event_bad;
  int mode;

  class C;
    task t();
    endtask
  endclass

  covergroup cg @@(end C::t);
    cp: coverpoint mode;
  endgroup

  cg cgi = new;
endmodule
