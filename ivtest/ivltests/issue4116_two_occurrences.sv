// IEEE 1800-2017/2023 23.11, 33.4.1.5: two live occurrences of one relative
// bind directive use their own declaration-scope configuration mappings.
config cfg;
  design root;
  default liblist b work;
  instance root.left liblist a work;
  instance root.right liblist b work;
  instance root.left.i liblist b work;
endconfig

module root;
  top left();
  top right();
  initial begin
    #2;
    $display("PASSED");
    $finish(0);
  end
endmodule

module top;
  leaf i();
  bind i helper #(.P(X)) injected();
endmodule

interface leaf;
  localparam int X = 17;
endinterface
