// Issue #3421 (IEEE 1800-2017/2023 33.3/33.4): a config selects library b's
// interface bus for the configured hierarchy. The interface port of user and
// the instance in top must both use b's 16-bit definition.
module top;
  bus i();
  user u(i);
endmodule

module user(bus p);
  initial $display("%0d", $bits(p.d));
endmodule

config cfg;
  design top;
  default liblist b work;
endconfig
