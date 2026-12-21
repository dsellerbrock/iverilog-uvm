// Issue #4249 (IEEE 1800-2017/2023 37.17 details 9, 12, 13, 19, 20,
// 26 and 28; 38.15, 38.19-38.21, 38.34): fixed variable-array words
// expose readable and writable VPI bits with declared ranges.
module issue4249_array_word_bits;
  logic [1:0] va [3:2];
  logic [0:1] asc [3:2];
  logic [-1:-2] neg [3:2];
  logic [0:0] one [3:2];
  logic sc [3:2];
  bit [1:0] bv [3:2];
  logic [1:0] vm [1:0][5:4];
  logic [1:0][3:0] mda [5:6][7:8];

  initial begin
    va[3] = 2'b10;
    asc[3] = 2'b10;
    neg[3] = 2'b10;
    one[3] = 1'b1;
    sc[3] = 1'b1;
    bv[3] = 2'b10;
    vm[1][5] = 2'b10;
    mda[6][8] = 8'h80;

    $probe4249;

    if (va[3] !== 2'b01) $fatal(1, "va[3] deposit changed neighbor: %b", va[3]);
    if (asc[3] !== 2'b10) $fatal(1, "asc[3] mutated: %b", asc[3]);
    if (neg[3] !== 2'b10) $fatal(1, "neg[3] mutated: %b", neg[3]);
    if (one[3] !== 1'b1) $fatal(1, "one[3] mutated: %b", one[3]);
    if (sc[3] !== 1'b1) $fatal(1, "sc[3] mutated: %b", sc[3]);
    if (bv[3] !== 2'b01) $fatal(1, "bv[3] deposit changed neighbor: %b", bv[3]);
    if (vm[1][5] !== 2'b10) $fatal(1, "vm[1][5] mutated: %b", vm[1][5]);
    if (mda[6][8] !== 8'h80) $fatal(1, "mda[6][8] mutated: %h", mda[6][8]);
    $finish;
  end
endmodule
