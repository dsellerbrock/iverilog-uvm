// IEEE 1800-2017/2023 21.2.1.2: %v displays strength and is not defined
// for a class handle. Each handle must take the normal incompatible-value
// warning path, with no vvp error on stderr.
module issue4629_class_handle_strength_format;
  class C;
    int x = 1;
  endclass
  class D;
    static C inst;
  endclass
  C c;
  C unset;

  initial begin
    c = new;
    D::inst = new;
    $display("var=[%v]", c);
    $display("unset=[%v]", unset);
    $display("static=[%v]", D::inst);
    $write("[%v]", c);
    $display;
  end
endmodule
