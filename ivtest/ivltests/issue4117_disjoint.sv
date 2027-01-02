// IEEE 1800-2017/2023 23.11, 33.4.1: two configured occurrences may select
// disjoint target definitions; each definition receives one bound instance.
config cfg;
  design root;
  default liblist a work;
  instance root.left liblist a work;
  instance root.right liblist b work;
endconfig
module root;
  top left();
  top right();
  initial begin
    #1;
    $display("DONE");
    $finish(0);
  end
endmodule
