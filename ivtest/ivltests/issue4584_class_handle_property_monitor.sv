// $monitor on scalar class-handle properties (class and virtual interface)
// must attach to a live property handle, not an object-stack temporary.
class C;
  int x;
endclass

class D;
  C h;
endclass

interface J;
  C h;
endinterface

module issue4584_class_handle_property_monitor;
  virtual J jv;
  J ju();
  D d;
  C c1, c2;

  initial begin
    c1 = new; c1.x = 1;
    c2 = new; c2.x = 2;
    ju.h = c1;
    jv = ju;
    d = new;
    d.h = c1;
    $monitor("t=%0t vh=%p dh=%p", $time, jv.h, d.h);
    #1 c1.x = 10;
    #1 ju.h = c2;
    #1 d.h = c2;
    #1;
  end
endmodule
