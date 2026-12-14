// IEEE 1800-2017/2023 Annex K: a uwire net has its own vpiNetType code,
// vpiUwire (13). The storage lowering must not turn it into vpiWire.
module top;
  uwire u;
  uwire [1:0] uv;
  uwire ua [2];
  wire w;
  wand wa;

  assign u = 1'b1;
  assign uv = 2'b10;
  assign ua[0] = 1'b0;
  assign ua[1] = 1'b1;
  assign w = 1'b1;
  assign wa = 1'b0;

  initial begin
    #1 $probe4508;
    $finish(0);
  end
endmodule
