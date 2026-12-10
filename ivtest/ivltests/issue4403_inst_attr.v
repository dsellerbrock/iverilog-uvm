/* IEEE 1800-2017 37.81 / 2023 37.83: an instantiation attribute belongs
   to the instance, is evaluated in the enclosing scope, and is reported
   separately from a definition attribute with the same name. */
(* shared = 11, defonly = 2 *) module child;
  parameter P = 3;
endmodule

module top;
  parameter P = 1;
  (* shared = 7, val = P *) child #(.P(9)) u0 ();
  child plain ();

  initial begin
    #1;
    $check_inst_attr1();
  end
endmodule
