// IEEE 1800-2017 7.4.6 / IEEE 1800-2023 7.4.5 and Table 7-1: reading an
// unpacked array with an invalid index returns the element type's default,
// 0 for a 2-state (bit) element and x for a 4-state (logic) element. This
// holds for constant and run-time indices alike.
module issue4383_param_array_oob;
  parameter bit [7:0] PB [4] = '{8'h20, 8'h21, 8'h22, 8'h23};
  parameter logic [7:0] PA [4] = '{8'h10, 8'h11, 8'h12, 8'h13};

  parameter bit [3:0] B2 [0:1][0:1] = '{'{4'h1, 4'h2}, '{4'h3, 4'h4}};
  parameter logic [7:0] L2 [0:1][0:1] = '{'{8'h11, 8'h12}, '{8'h13, 8'h14}};

  // Descending and ascending declared bounds, including a negative low bound.
  parameter logic [7:0] ASC [-2:1] = '{8'ha0, 8'ha1, 8'ha2, 8'ha3};
  parameter bit [7:0] BASC [1:4] = '{8'hb1, 8'hb2, 8'hb3, 8'hb4};

  integer i, j;

  initial begin
    i = 5;
    j = 1;

    // Constant out-of-range reads.
    if (PB[5] !== 8'h00) $fatal(1, "constant PB[5] is %h", PB[5]);
    if (PA[5] !== 8'hxx) $fatal(1, "constant PA[5] is %h", PA[5]);

    // Run-time out-of-range reads.
    if (PB[i] !== 8'h00) $fatal(1, "run-time PB[i] is %h", PB[i]);
    if (PA[i] !== 8'hxx) $fatal(1, "run-time PA[i] is %h", PA[i]);

    // In-range reads keep their element value.
    if (PB[0] !== 8'h20) $fatal(1, "PB[0] is %h", PB[0]);
    if (PA[2] !== 8'h12) $fatal(1, "PA[2] is %h", PA[2]);
    if (PB[i - 5] !== 8'h20) $fatal(1, "PB[i-5] is %h", PB[i - 5]);

    // Part select after an out-of-range array index.
    if (PB[i][3:0] !== 4'h0) $fatal(1, "PB[i][3:0] is %h", PB[i][3:0]);
    if (PA[i][3:0] !== 4'hx) $fatal(1, "PA[i][3:0] is %h", PA[i][3:0]);

    // Multidimensional arrays: one bad index, then both bad.
    if (B2[i][j] !== 4'h0) $fatal(1, "B2[i][j] is %h", B2[i][j]);
    if (L2[i][j] !== 8'hxx) $fatal(1, "L2[i][j] is %h", L2[i][j]);
    if (L2[1][i] !== 8'hxx) $fatal(1, "L2[1][i] is %h", L2[1][i]);
    if (B2[1][1] !== 4'h4) $fatal(1, "B2[1][1] is %h", B2[1][1]);

    // Negative and ascending declared bounds.
    i = -2;
    if (ASC[i] !== 8'ha0) $fatal(1, "ASC[-2] is %h", ASC[i]);
    if (BASC[i] !== 8'h00) $fatal(1, "BASC[-2] is %h", BASC[i]);
    i = 1;
    if (ASC[i] !== 8'ha3) $fatal(1, "ASC[1] is %h", ASC[i]);
    if (BASC[4] !== 8'hb4) $fatal(1, "BASC[4] is %h", BASC[4]);
    i = -10;
    if (ASC[i] !== 8'hxx) $fatal(1, "ASC[-10] is %h", ASC[i]);

    $display("PASSED");
    $finish(0);
  end
endmodule
