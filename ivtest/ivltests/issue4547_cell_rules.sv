// IEEE 1800-2017/2023 33.4.1.4-33.4.1.6: a cell use rule selects b.bus for
// the interface instance, its interface port, modport port and virtual type.
config cfg;
  design top;
  default liblist a work;
  cell bus use b.bus;
endconfig

module top;
  bus i();
  user u(i);
  bus_mp m(i);
  virtual bus v = i;
  initial begin
    #1;
    if ($bits(v.d) != 16)
      $fatal(1, "virtual width %0d", $bits(v.d));
    $display("virtual ok");
    $display("PASSED");
    $finish(0);
  end
endmodule

module user(bus p);
  initial begin
    if ($bits(p.d) != 16)
      $fatal(1, "port width %0d", $bits(p.d));
    $display("port ok");
  end
endmodule

module bus_mp(bus.mp p);
  initial begin
    if ($bits(p.d) != 16)
      $fatal(1, "modport width %0d", $bits(p.d));
    $display("modport ok");
  end
endmodule
