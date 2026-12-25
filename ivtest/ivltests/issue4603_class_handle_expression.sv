// IEEE 1800-2017/2023 21.2.1, 21.2.3: a class-handle expression is a
// temporary object-stack value that cannot be formatted by $strobe later.
module issue4603_class_handle_expression;
  class C; int x; endclass
  C a = new, b = new;
  bit s;
  initial $strobe("%p", s ? a : b);
endmodule
