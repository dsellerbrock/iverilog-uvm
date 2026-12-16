module issue3053_implicit_decl;
  for (genvar i = 0; i < 2; i++) begin : g
    wire bit_value = 1;
  end
  if (1) begin
    wire other = 1;
  end
  initial begin
    $probe_implicit_decl;
    $finish;
  end
endmodule
