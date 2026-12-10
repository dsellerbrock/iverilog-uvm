// IEEE 1800-2017/2023 25.10: a module using an interface modport may
// access an interface typedef through that modport, and assigning the
// interface's enum member to a variable declared with that typedef is
// legal — both name the same declared enum type. Pre-fix, Icarus
// rejected `tmp = p.q' with "Enumeration type mismatch in assignment"
// because the modport typedef resolved to the interface layout scope's
// enum while the member resolved to the concrete instance scope's enum.
interface bus;
  typedef enum {NO,YES} choice;
  choice q;
  modport rx(input q);
  modport mon(input q);
endinterface

module reader(bus.rx p, bus.mon m);
  typedef p.choice choice_t;   // issue reproducer: typedef via modport
  typedef m.choice choice_m;   // second modport exposes the same typedef
  choice_t tmp;
  choice_m tmp2;
  initial begin
    #1;
    tmp = p.q;
    if (tmp !== p.YES) begin
      $display("FAIL: enum value mismatch"); $fatal(1);
    end
    tmp2 = p.q;                // same enum through the second typedef
    if (tmp2 !== tmp) begin
      $display("FAIL: second modport typedef mismatch"); $fatal(1);
    end
    $display("PASS");
  end
endmodule

module top;
  bus a();
  reader r(a.rx, a.mon);
  initial begin
    a.q = a.YES;               // same-enum assignment without a modport
  end
endmodule
