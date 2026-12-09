// Issues #4091 and #4093 (part 1/2 of #3584, part 1/6 of #3585): concurrent
// property declarations are scope-owned VPI objects (vpiPropertyDecl, IEEE
// 1800-2017 37.49, 1800-2023 37.51) in module, generate and package scopes,
// while an assertion instance keeps its own VPI identity.
package pkg4093;
  property pkg_prop; 1; endproperty
endpackage

module cell4093;
  logic a, b;
  property cell_prop; a |-> b; endproperty
  initial begin
    a = 0;
    b = 0;
  end
endmodule

module issue4093_property_decl;
  logic a, b, clk;

  // Declared but never asserted.
  property unused_prop; a |-> b; endproperty

  // Asserted: the declaration object and the assertion instance are distinct.
  property asserted_prop; @(posedge clk) a |-> b; endproperty
  ap: assert property (asserted_prop);

  generate
    if (1) begin : live
      property live_prop; a; endproperty
    end
    if (0) begin : dead
      property dead_prop; a; endproperty
    end
  endgenerate

  // One declaration, two elaborated instances with distinct identities.
  cell4093 i1();
  cell4093 i2();

  initial begin
    clk = 0;
    a = 1;
    b = 1;
    $prop4093_check;
  end

  initial #1 $finish;
endmodule
