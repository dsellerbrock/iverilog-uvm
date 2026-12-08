typedef logic [3:0] nibble_t;

module sub(input collapsed);
endmodule

module top(output wire sink);
  wire implied;
  wire signed [3:2] signed_vec;
  wire [0:0] one_bit;
  wire nibble_t nib;
  wire link;

  assign implied = 1'b1;
  assign signed_vec = 2'd2;
  assign one_bit = 1'b1;
  assign nib = 4'h5;
  sub u(link);
  assign sink = link;

  initial begin
    #1 $probe_net_typespec;
  end
endmodule
