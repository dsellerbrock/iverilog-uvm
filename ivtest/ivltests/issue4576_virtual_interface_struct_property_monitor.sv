// IEEE 1800-2017/2023 21.2.3: $monitor re-displays an unpacked-struct
// property read through a virtual interface after whole-property and
// member writes, and ignores a repeated assignment of the same value.
module issue4576_virtual_interface_struct_property_monitor;
  interface I;
    typedef struct { int a; int b; } rec_t;
    rec_t st;
  endinterface
  virtual I v;
  I u();

  initial begin
    u.st = '{1, 2};
    v = u;
    $display("disp=%p", v.st);
    $monitor("st=%p", v.st);
    #1 u.st.a = 3;
    #1 v.st = '{4, 5};
    #1 v.st = '{4, 5};   // same value, no change
    #1 u.st = '{6, 7};
    #1;
  end
endmodule
