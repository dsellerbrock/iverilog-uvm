// IEEE 1800-2017/2023 37.26/37.28: value parameters expose built-in
// and single-range typespecs, with declaration bounds and effective types.
module issue4036_param_child #(parameter U = 1, parameter V = 1,
                               parameter byte CB = 1) ();
endmodule
module issue4036_param_builtin_typespec;
  parameter integer A = 1;
  parameter int I = 2;
  parameter int unsigned IU = 3;
  parameter byte B = 2;
  parameter shortint SH = 3;
  parameter longint LI = 4;
  parameter time T = 5;
  parameter bit SC = 1;
  parameter logic SC2 = 1;
  parameter bit [0:0] R0 = 1;
  parameter logic [0:0] LR0 = 1;
  parameter logic [3:0] L = 4'h5;
  parameter real R = 1.5;
  parameter shortreal SR = 2.5;
  parameter string S = "x";
  parameter logic [23:0] PSTR = "abc";
  parameter UNT = 7;
  parameter UNR = 2.5;
  localparam int LP = 6;

  issue4036_param_child #(.U(4'sb1010), .V(3.25)) c0();
  issue4036_param_child #(.U(8'sb11111111), .V(4'sb1000),
                          .CB(16'h0102)) c1();

  initial #1 $finish(0);
endmodule
