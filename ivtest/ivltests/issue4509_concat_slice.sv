// IEEE 1800-2017/2023 10.10: an in-range fixed-array slice item of an
// unpacked array concatenation keeps its element values, for ascending and
// descending declared ranges, alone and next to a scalar item.
module top;
  int src[0:3];
  int dsc[3:0];
  int fa[0:1];
  int fb[0:1];
  int fc[0:2];
  initial begin
    src[0] = 10; src[1] = 11; src[2] = 12; src[3] = 13;
    dsc[3] = 20; dsc[2] = 21; dsc[1] = 22; dsc[0] = 23;
    fa = {src[1:2]};
    fb = {dsc[2:1]};
    fc = {src[1:2], 99};
    if (fa[0] == 11 && fa[1] == 12 && fb[0] == 21 && fb[1] == 22
        && fc[0] == 11 && fc[1] == 12 && fc[2] == 99)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
