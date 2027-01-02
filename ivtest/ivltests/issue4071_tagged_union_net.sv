// IEEE 1800-2017/2023 7.3.2, 37.26: a packed tagged union net exposes its
// declared typespec, members, active payload view, and preserved tag.
module issue4071_tagged_union_net;
  typedef union tagged packed {
    void none;
    bit [3:0] nibble;
    logic [7:0] value;
  } tt;

  wire tt tnet;
  logic [9:0] tdrv;
  tt tvar;

  assign tnet = tdrv;

  initial begin
    tdrv = 10'b01_0000_1001;
    tvar = tagged value 8'hA5;
    #1 $probe4071;
    tdrv = 10'b10_1010_0101;
    #1 $probe4071;
  end
endmodule
