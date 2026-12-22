// Unpacked array words mapped onto scalar ports of a module instance array
// are the vpiHighConn of each element port (IEEE 1800-2017/2023 23.3.3.5,
// 37.14). The actual ranges differ from the instance range in direction and
// nonzero bounds; canonical word identity, declared index, parent, type and
// live values must match the actual array element.
module issue3878_child(input logic [7:0] d, output wire [7:0] q);
  assign q = d + 8'd1;
endmodule

module issue3878_mapped_unpacked_array_words;
  logic [7:0] din [5:4];
  wire [7:0] dout [6:7];

  issue3878_child inst[2:3](.d(din), .q(dout));

  initial begin
    din[5] = 8'h20;
    din[4] = 8'h10;
    #1;
    if (dout[6] !== 8'h21 || dout[7] !== 8'h11)
      $fatal(1, "mapping failed: dout[6]=%h dout[7]=%h", dout[6], dout[7]);
    $issue3878_probe;
    $display("PASS: dout[6]=%h dout[7]=%h", dout[6], dout[7]);
    $finish;
  end
endmodule
