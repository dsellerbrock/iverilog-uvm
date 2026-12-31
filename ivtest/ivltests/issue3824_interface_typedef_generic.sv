// IEEE 1800-2017/2023 6.18 and 25.10: a typedef selected through a generic
// interface port resolves against the connected concrete interface, keeping
// the actual instance's enum width and values.
interface bus3;
  typedef enum logic [2:0] {NO = 3'd0, YES = 3'd5} choice;
  choice q;
  modport rx(input q);
endinterface

interface bus9;
  typedef enum logic [8:0] {NO = 9'd0, YES = 9'h105} choice;
  choice q;
  modport rx(input q);
endinterface

module generic_reader(interface.rx p);
  typedef p.choice choice_t;
  choice_t tmp;
  task automatic report;
    tmp = p.q;
    if (tmp != p.YES)
      $display("FAILED generic W=%0d tmp=%0h yes=%0h",
               $bits(choice_t), tmp, p.YES);
    else
      $display("GENERIC W=%0d tmp=%0h yes=%0h",
               $bits(choice_t), tmp, p.YES);
  endtask
endmodule

module bare_reader(interface p);
  typedef p.choice choice_t;
  choice_t tmp;
  task automatic report;
    tmp = p.q;
    if (tmp != p.YES)
      $display("FAILED bare W=%0d tmp=%0h", $bits(choice_t), tmp);
    else
      $display("BARE W=%0d tmp=%0h", $bits(choice_t), tmp);
  endtask
endmodule

module issue3824_interface_typedef_generic;
  bus3 a();
  bus9 b();
  generic_reader ga(a);
  generic_reader gb(b);
  bare_reader ba(a);
  bare_reader bb(b);

  initial begin
    a.q = a.YES;
    b.q = b.YES;
    #1;
    ga.report();
    gb.report();
    ba.report();
    bb.report();
    $display("DONE");
  end
endmodule
