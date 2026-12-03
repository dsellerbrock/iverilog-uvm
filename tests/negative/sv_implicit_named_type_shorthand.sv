// NEG-DIAG: Implicit named parameter assignment
// NEG-DIAG-COUNT: 1
// IEEE 1800-2017/2023 23.10.2.2: the parameter expression is optional but
// the parentheses are not. A bare `.T` (type parameter) is a nonstandard
// extension and must be rejected in strict modes (accepted only under
// -gcommercial-unsafe).
class sv_implicit_named_type_shorthand_box #(type T = int);
endclass

class sv_implicit_named_type_shorthand_probe #(type T = byte);
  static function bit check();
    sv_implicit_named_type_shorthand_box #(.T) inst;
    return 1'b1;
  endfunction
endclass

module sv_implicit_named_type_shorthand;
endmodule
