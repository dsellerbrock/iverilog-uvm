// IEEE 1800-2017/2023 20.6.2 and 23.3.3.4/25.5: $bits of a fixed-size
// physical interface member uses the actual instance's parameter-specialized
// type, including through a relay, named binding, and wildcard binding.
`timescale 1ns/1ps
interface bus #(parameter W = 4);
  logic [W-1:0] q;
  modport rx(input q);
endinterface

module reader(bus.rx p);
  localparam N = $bits(p.q);
  generate
    if (N == 9) begin : wide
      initial begin
        #1;
        if (p.q !== 9'h1a5)
          $display("FAILED: wide reader got %h", p.q);
        else
          $display("WIDE %h", p.q);
      end
    end else begin : narrow
      initial begin
        #1;
        if (p.q !== 4'ha)
          $display("FAILED: narrow reader got %h", p.q);
        else
          $display("NARROW %h", p.q);
      end
    end
  endgenerate
endmodule

module relay(bus.rx p);
  reader r(p);
endmodule

module wildcard_reader(bus.rx p);
  reader r(.*);
endmodule

module issue3822_early_interface_width;
  bus #(4) b4();
  bus #(9) b9();
  reader r4(b4);
  reader r9(.p(b9));
  relay l4(b4);
  relay l9(.p(b9));
  wildcard_reader w4(.p(b4));
  wildcard_reader w9(.p(b9));

  initial begin
    b4.q = 4'ha;
    b9.q = 9'h1a5;
    #2;
    $display("DONE");
    $finish;
  end
endmodule
