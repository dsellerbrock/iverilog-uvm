// Issue #4091 (part 1/2 of #3584): concurrent property declarations are
// scope-owned VPI objects (vpiPropertyDecl, IEEE 1800-2017 37.49 and
// 1800-2023 37.51) in module, generate and package scopes.
package pkg4091;
  property pkg_prop; 1; endproperty
endpackage

module issue4091_property_decl;
  logic a, b;

  property top_prop; a |-> b; endproperty

  generate
    if (1) begin : gen
      property gen_prop; a; endproperty
    end
  endgenerate

  initial begin
    $prop4091_setup;
    a = 1;
    b = 1;
  end

  initial begin
    #1 $prop4091_check;
    $finish;
  end
endmodule
