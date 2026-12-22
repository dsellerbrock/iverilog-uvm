// IEEE 1800-2017/2023 33.4.1.5: an interface outside the configured liblist
// does not resolve through the default module table.
config cfg;
  design top;
  default liblist work;
endconfig

module top;
  virtual bus v;
endmodule
