/* IEEE 1800-2017 37.81 / 2023 37.83: a VPI module handle exposes the
   attributes written on the module definition. They are evaluated once
   per concrete scope after defparams, so each instance sees its final
   parameter values. */
(* flag = 1, byteattr = 8'b11110001, rr = 2.5 *) module top;
  sub u0 ();
  sub u1 ();
  plain p0 ();

  initial begin
    #1;
    $check_module_attrs();
  end
endmodule

(* wattr = 7 *) module sub;
endmodule

module plain;
endmodule
