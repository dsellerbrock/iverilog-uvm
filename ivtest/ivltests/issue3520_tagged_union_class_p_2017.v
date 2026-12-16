module issue3520_tagged_union_class_p_2017;
  typedef union tagged { int Number; void Empty; } first_t;
  class C;
    first_t u;
    int n;
  endclass
  C h;
  initial begin
    h = new;
    h.u = tagged Number (5);
    h.n = 2;
    $display("obj %p", h);
  end
endmodule
