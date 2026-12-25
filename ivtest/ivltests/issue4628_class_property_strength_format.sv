// IEEE 1800-2017/2023 21.2.1.2: %v displays strength and is not defined
// for a class property value. Each property must take the normal
// incompatible-value warning path instead of aborting vvp.
module issue4628_class_property_strength_format;
  class C;
    int i = 1;
    bit b = 1;
    logic [3:0] v = 4'h5;
  endclass
  C c;

  initial begin
    c = new;
    $display("int=[%v]", c.i);
    $display("bit=[%v]", c.b);
    $display("vec=[%v]", c.v);
    $write("[%v]", c.i);
    $display;
  end
endmodule
