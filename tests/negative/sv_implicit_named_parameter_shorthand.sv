// NEG-DIAG: Implicit named parameter assignment
// NEG-DIAG-COUNT: 1
// IEEE 1800-2017/2023 23.10.2.2: the parameter expression is optional but
// the parentheses are not. A bare `.N` is a nonstandard extension and must
// be rejected in strict modes (accepted only under -gcommercial-unsafe).
module sv_implicit_named_parameter_shorthand_leaf #(parameter int N=1) (); endmodule
module sv_implicit_named_parameter_shorthand;
  localparam int N=3;
  sv_implicit_named_parameter_shorthand_leaf #(.N) inst ();
endmodule
