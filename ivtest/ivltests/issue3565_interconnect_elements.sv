module driver(output wire out);
  assign out = 1'b1;
endmodule

module top;
  interconnect ic;
  interconnect [3:0] packed_links;
  interconnect [1:0] unpacked_links [0:1];
  wire w;
  wire [3:0] v;
  wire n2 [0:1];

  driver d(ic);
  driver d0(packed_links[0]);
  driver u0(unpacked_links[0][0]);
  driver dw(w);
  driver dv(v[0]);
  driver dn(n2[0]);

  initial begin
    #1 $probe_interconnect_elements;
    $finish;
  end
endmodule
