// Issue #4080: static VPI expressions for port connections must preserve
// variable bit and indexed part selects in their source form.
module leaf(input logic [2:0] d, input logic [2:0] e);
endmodule

module top;
  logic [7:0] raw;
  logic [0:7] asc;
  int idx;
  int base;

  leaf u(.d({raw[idx], raw[base +: 2]}),
         .e({asc[idx], asc[base -: 2]}));

  initial begin
    raw = 8'b1011_0010;
    asc = 8'b1011_0010;
    idx = 1;
    base = 4;
    #1;
    $select4080;
    idx = 6;
    base = 2;
    #1;
    $select4080;
    $finish;
  end
endmodule
