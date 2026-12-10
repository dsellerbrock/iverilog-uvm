/* IEEE 1800-2017 37.81 / 2023 37.83: one annotation on a module
   instantiation statement applies to every declarator, every array
   element and every generated instance. A repeated name keeps the last
   value, and an unannotated declarator gets no instance attribute. */
(* tag = 10 *) module leaf;
endmodule

module top;
  (* tag = 1 *) leaf a (), b ();
  (* tag = 2 *) leaf arr [1:0] ();
  for (genvar i = 0; i < 2; i++) begin : g
    (* tag = 3 *) leaf ci ();
  end
  (* dup = 1, dup = 2 *) leaf d ();
  leaf plain ();

  initial begin
    #1;
    $check_inst_attr2();
  end
endmodule
