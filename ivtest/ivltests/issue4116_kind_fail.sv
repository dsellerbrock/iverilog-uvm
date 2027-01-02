// IEEE 1800-2017/2023 23.11, 33.4.1.5: the configured bind cell must still
// be a legal interface-target kind.
config cfg;
  design top;
  default liblist b work;
  instance top.i liblist a;
endconfig

module top;
  leaf i();
  bind i helper injected();
endmodule
