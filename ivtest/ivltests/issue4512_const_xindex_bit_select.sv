// IEEE 1800-2017/2023 11.5.1: a constant x/z index into a packed array
// selects an undefined element, so a bit select below it is undefined
// (zero for a 2-state net). The whole-element read (#4287) and the
// part-select path (#4510) must keep working.
module top;
  logic [1:0][7:0] pk;
  bit   [1:0][7:0] bk;
  initial begin
    pk = 16'h1234;
    bk = 16'h1234;
    $display("xbit=%b zbit=%b twostate=%b all=%b",
             pk[1'bx][3], pk[1'bz][2], bk[1'bx][2], pk[1'bx]);
    $display("defined=%b %b part=%b", pk[0][2], pk[1][2], pk[1'bx][7:4]);
    if (pk[1'bx][3] === 1'bx && pk[1'bz][2] === 1'bx
        && bk[1'bx][2] === 1'b0 && pk[1'bx] === 8'bxxxxxxxx
        && pk[0][2] === 1'b1 && pk[1][2] === 1'b0
        && pk[1'bx][7:4] === 4'bxxxx)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
