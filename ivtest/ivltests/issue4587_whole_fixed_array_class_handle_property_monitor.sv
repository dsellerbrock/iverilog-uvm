// $monitor on a whole fixed-array class-handle property must format and
// track every array element for virtual interfaces and class objects.
class C;
  int x;
endclass

class D;
  C harr[2];
endclass

interface J;
  C harr[2];
endinterface

module issue4587_whole_fixed_array_class_handle_property_monitor;
  virtual J jv;
  J ju();
  D d;
  C c1, c2;

  initial begin
    c1 = new; c1.x = 1;
    c2 = new; c2.x = 2;
    ju.harr[0] = c1; ju.harr[1] = c2;
    jv = ju;
    d = new;
    d.harr[0] = c1; d.harr[1] = c2;
    $display("disp vh=%p dh=%p", jv.harr, d.harr);
    $monitor("mon vh=%p dh=%p", jv.harr, d.harr);
    #1 ju.harr[0] = c2;
    #1 d.harr[1] = c1;
    #1;
  end
endmodule
