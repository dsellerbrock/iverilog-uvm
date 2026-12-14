module leaf #(parameter int N=1) (); endmodule
module tb;
  localparam int N=3;
  leaf #(.N) inst ();
endmodule
EOF