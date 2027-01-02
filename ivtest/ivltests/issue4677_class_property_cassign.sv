// IEEE 1800-2017/2023 10.6.1: a whole class-property reference is a singular
// variable target for procedural continuous assignment and deassignment.
class issue4677_holder;
  int p;
  logic [7:0] q;
  real r;
endclass

module issue4677_class_property_cassign;
  issue4677_holder c;
  logic [7:0] src;
  real rsrc;

  initial begin
    c = new;
    c.p = 0;
    c.q = 8'h00;
    c.r = 0.0;
    src = 8'h3c;
    rsrc = 1.5;

    assign c.p = 1;
    #1 if (c.p !== 1) $fatal(1, "constant assign p=%0d", c.p);
    c.p = 99;
    #1 if (c.p !== 1) $fatal(1, "active assign p=%0d", c.p);
    deassign c.p;
    c.p = 2;
    #1 if (c.p !== 2) $fatal(1, "deassigned p=%0d", c.p);

    assign c.q = src;
    #1 if (c.q !== 8'h3c) $fatal(1, "live assign q=%02h", c.q);
    src = 8'ha5;
    #1 if (c.q !== 8'ha5) $fatal(1, "live source q=%02h", c.q);
    c.q = 8'h11;
    #1 if (c.q !== 8'ha5) $fatal(1, "active assign write q=%02h", c.q);
    deassign c.q;
    c.q = 8'h22;
    #1 if (c.q !== 8'h22) $fatal(1, "deassigned q=%02h", c.q);
    src = 8'h5a;
    #1 if (c.q !== 8'h22) $fatal(1, "released q=%02h", c.q);

    assign c.r = rsrc;
    #1 if (c.r != 1.5) $fatal(1, "real assign r=%0.2f", c.r);
    rsrc = 2.5;
    #1 if (c.r != 2.5) $fatal(1, "real source r=%0.2f", c.r);
    deassign c.r;
    c.r = 3.25;
    #1 if (c.r != 3.25) $fatal(1, "deassigned r=%0.2f", c.r);

    $display("PASSED");
  end
endmodule
