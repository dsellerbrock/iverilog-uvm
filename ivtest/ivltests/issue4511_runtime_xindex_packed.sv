// IEEE 1800-2017/2023 11.5.1: a run-time x/z index into a packed array
// selects an undefined element, so a bit select and a part select below
// it are undefined (zero for a 2-state net).
module top;
  logic [1:0][7:0] pk;
  bit   [1:0][7:0] bk;
  logic [31:0] i;
  initial begin
    pk = 16'h1234;
    bk = 16'h1234;
    i = 1'bx;
    $display("xbit=%b zbit=%b twostate=%b all=%b",
             pk[i][3], pk[1'bz][2], bk[i][2], pk[i]);
    $display("defined=%b %b part=%b", pk[0][2], pk[1][2], pk[i][7:4]);
    if (pk[i][3] === 1'bx && bk[i][2] === 1'b0
        && pk[i] === 8'bxxxxxxxx
        && pk[0][2] === 1'b1 && pk[1][2] === 1'b0
        && pk[i][7:4] === 4'bxxxx)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
