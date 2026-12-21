// IEEE 1800-2017/2023 6.22.2, 7.6 and 11.4.11: whole fixed-array
// procedural conditionals pair elements by declared left-to-right position,
// independently of bounds and directions, and retain the Table 7-1 leaf
// defaults under an ambiguous condition.
module issue3832_procedural_array_conditional;
  logic sel;
  int A[0:1] = '{1, 5};
  int B[2:3] = '{1, 7};
  int D[0:1];

  int An[-1:0] = '{1, 5};
  int Bn[-2:-1] = '{1, 7};
  int Dn[1:0];

  int A2[2:3][0:1] = '{'{1, 2}, '{3, 4}};
  int B2[4:5][5:4] = '{'{1, 9}, '{8, 4}};
  int D2[0:1][1:0];

  logic [3:0] LA[0:1] = '{4'd1, 4'd5};
  logic [3:0] LB[2:3] = '{4'd1, 4'd7};
  logic [3:0] LD[1:0];

  bit [3:0] BA[0:1] = '{4'd1, 4'd5};
  bit [3:0] BB[2:3] = '{4'd1, 4'd7};
  bit [3:0] BD[1:0];

  initial begin
    sel = 1'bx;
    D = sel ? A : B;
    if (D[0] !== 1 || D[1] !== 0)
      $fatal(1, "X selection did not map A[0:1]/B[2:3] to D[0:1]");

    sel = 1'bz;
    D = sel ? A : B;
    if (D[0] !== 1 || D[1] !== 0)
      $fatal(1, "Z selection did not use Table 7-1 defaults");

    sel = 1'b1;
    D = sel ? A : B;
    if (D[0] !== 1 || D[1] !== 5)
      $fatal(1, "true selection did not map A[0:1] to D[0:1]");

    sel = 1'b0;
    D = sel ? A : B;
    if (D[0] !== 1 || D[1] !== 7)
      $fatal(1, "false selection did not map B[2:3] to D[0:1]");

    sel = 1'bx;
    Dn = sel ? An : Bn;
    if (Dn[1] !== 1 || Dn[0] !== 0)
      $fatal(1, "descending destination did not use Table 7-1 defaults");

    sel = 1'b1;
    Dn = sel ? An : Bn;
    if (Dn[1] !== 1 || Dn[0] !== 5)
      $fatal(1, "descending destination did not map the true arm");

    sel = 1'b0;
    Dn = sel ? An : Bn;
    if (Dn[1] !== 1 || Dn[0] !== 7)
      $fatal(1, "descending destination did not map the false arm");

    sel = 1'bx;
    D2 = sel ? A2 : B2;
    if (D2[0][1] !== 1 || D2[0][0] !== 0
        || D2[1][1] !== 0 || D2[1][0] !== 4)
      $fatal(1, "mixed-direction 2-D X selection merge failed");

    sel = 1'b1;
    D2 = sel ? A2 : B2;
    if (D2[0][1] !== 1 || D2[0][0] !== 2
        || D2[1][1] !== 3 || D2[1][0] !== 4)
      $fatal(1, "mixed-direction 2-D true selection mapping failed");

    sel = 1'b0;
    D2 = sel ? A2 : B2;
    if (D2[0][1] !== 1 || D2[0][0] !== 9
        || D2[1][1] !== 8 || D2[1][0] !== 4)
      $fatal(1, "mixed-direction 2-D false selection mapping failed");

    sel = 1'bx;
    LD = sel ? LA : LB;
    if (LD[1] !== 4'b0001 || LD[0] !== 4'bxxxx)
      $fatal(1, "4-state element default was not all x");
    BD = sel ? BA : BB;
    if (BD[1] !== 4'b0001 || BD[0] !== 4'b0000)
      $fatal(1, "2-state element default was not zero");

    sel = 1'b1;
    LD = sel ? LA : LB;
    if (LD[1] !== 4'b0001 || LD[0] !== 4'd5)
      $fatal(1, "4-state true selection mapping failed");
    BD = sel ? BA : BB;
    if (BD[1] !== 4'b0001 || BD[0] !== 4'd5)
      $fatal(1, "2-state true selection mapping failed");

    sel = 1'b0;
    LD = sel ? LA : LB;
    if (LD[1] !== 4'b0001 || LD[0] !== 4'd7)
      $fatal(1, "4-state false selection mapping failed");
    BD = sel ? BA : BB;
    if (BD[1] !== 4'b0001 || BD[0] !== 4'd7)
      $fatal(1, "2-state false selection mapping failed");

    D = 1'b1 ? A : B;
    if (D[0] !== 1 || D[1] !== 5)
      $fatal(1, "constant true selection failed");
    D = 1'b0 ? A : B;
    if (D[0] !== 1 || D[1] !== 7)
      $fatal(1, "constant false selection failed");

    D[0] = 99;
    D[1] = 88;
    sel = 1'bx;
    D <= sel ? A : B;
    if (D[0] !== 99 || D[1] !== 88)
      $fatal(1, "NBA changed the destination before the NBA update");
    #1;
    if (D[0] !== 1 || D[1] !== 0)
      $fatal(1, "NBA X selection did not use mapped Table 7-1 defaults");

    $display("PASSED");
    $finish(0);
  end
endmodule
