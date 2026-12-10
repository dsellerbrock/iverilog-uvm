module child(output triand [3:2] o [2:3]);
  assign o[2] = 2'b10;
  assign o[3] = 2'b01;
endmodule
module mid(output interconnect [3:2] io [2:3]);
  child c(.o(io));
endmodule
module top;
  triand [3:2] words [2:3];
  wire [3:2] wires [2:3];
  wire [3:2] plain [2:3];
  mid m(.io(wires));
  assign words[2] = 2'b10;
  assign words[3] = 2'b01;
  assign plain[2] = 2'b11;
  assign plain[3] = 2'b00;
  initial begin
    #1 $probe4393;
    #1 $finish;
  end
endmodule
