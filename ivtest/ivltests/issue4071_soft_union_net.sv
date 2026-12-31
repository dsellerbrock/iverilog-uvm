// IEEE 1800-2023 7.3.1, 37.26: a soft packed union net remains distinct
// from a hard packed union and keeps a right-justified narrow member view.
module issue4071_soft_union_net;
  typedef union soft packed {
    bit [7:0] bytes;
    bit [3:0] low_nibble;
  } st;
  typedef union packed {
    bit [7:0] a;
    bit [7:0] b;
  } hard_t;

  wire st snet;
  wire hard_t hnet;
  logic [7:0] sdrv;
  logic [7:0] hdrv;
  assign snet = sdrv;
  assign hnet = hdrv;

  initial begin
    sdrv = 8'ha5;
    hdrv = 8'h3c;
    #1 $probe4071_soft;
  end
endmodule
