// IEEE 1800-2017/2023 11.4.12.2: a generic class body must defer concat
// operand conversion until its type parameter is specialized. Once T is
// concretely int, mixing that operand with a string expression converts it
// to string.
class sv_typed_string_concat_type_parameter_bad #(type T = int);
  static function string describe(T value);
    string prefix = "prefix";
    return {prefix, value};
  endfunction
endclass

module sv_typed_string_concat_type_parameter_fail;
  initial $display("%s",
    sv_typed_string_concat_type_parameter_bad#(int)::describe(65));
endmodule
