// IEEE 1800-2017/2023 11.5.1: a constant x/z index into a packed array
// selects an undefined element, so a part select of that element is
// undefined as well (zeros for a 2-state net). Defined indices and the
// #4287 whole-element read are unchanged.
module top;
  logic [1:0][7:0] pk;
  bit   [1:0][7:0] bk;
  initial begin
    pk = 16'h1234;
    bk = 16'h1234;
    $display("part=%b zpart=%b whole=%b twostate=%b",
             pk[1'bx][7:4], pk[1'bz][7:4], pk[1'bx][7:0], bk[1'bx][7:4]);
    $display("defined=%b %b", pk[0][7:4], pk[1][7:4]);
    if (pk[1'bx][7:4] === 4'bxxxx && pk[1'bz][7:4] === 4'bxxxx
        && pk[1'bx][7:0] === 8'bxxxxxxxx && bk[1'bx][7:4] === 4'b0000
        && pk[0][7:4] === 4'b0011 && pk[1][7:4] === 4'b0001)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
