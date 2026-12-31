// IEEE 1800-2017/2023 6.18 and 25.10: a typedef selected through a named
// physical interface port resolves against the connected concrete interface
// even when the interface instance is written after the consumer. The alias
// also keeps the provider width for a local enum base, and forwarding through
// a relay preserves the binding.
interface bus_if #(parameter int W = 4);
  typedef logic [W-1:0] base_t;
  typedef enum base_t { ZERO = 0, ONE = 1 } choice_t;
  choice_t q;
  initial q = ONE;
endinterface

module named_reader(bus_if bus);
  typedef bus.choice_t choice_t;
  choice_t tmp;
  initial begin
    #10;
    tmp = bus.q;
    $display("NAMED W=%0d tmp=%0d lit=%0d", $bits(choice_t), tmp, bus.ONE);
  end
endmodule

module relay(bus_if bus);
  named_reader r(bus);
endmodule

module wide_reader(bus_if bus);
  typedef bus.base_t base_t;
  typedef enum base_t { LOW = 9'h001, HIGH = 9'h1ff } local_t;
  local_t l;
  initial begin
    #10;
    l = HIGH;
    $display("WIDE base=%0d local=%0d l=%0h", $bits(base_t), $bits(local_t), l);
  end
endmodule

module issue3823_interface_typedef_named_port;
  relay relay9(b9);
  wide_reader wide9(b9);
  named_reader direct4(b4);
  bus_if #(9) b9();
  bus_if #(4) b4();

  initial begin
    #20;
    $display("DONE");
  end
endmodule
