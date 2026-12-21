// IEEE 1800 37.59/37.62 select operands: assignment LHS/RHS select handles
// preserve the source-facing index, range and direction, expose their parent
// signal or unpacked-array word, and evaluate current values on demand.
module top;
  reg [7:0] desc;
  reg [0:7] asc;
  reg [7:0] mem [2:6];
  reg [7:0] src;
  reg [2:0] sel;
  reg [3:0] idx;
  reg [3:0] bitidx;
  reg bitv;

  task run;
    begin
      asc[2:5] = src;
      mem[4][3:1] = src;
      mem[sel][7:4] = src;
      mem[sel][idx +: 3] = src;
      {desc[3:2], asc[1:4], mem[sel][1:0]} = src;
      src = asc[2:5];
      src = mem[4][3:1];
      src = mem[sel][7:4];
      src = mem[sel][idx +: 3];
      src = {desc[3:2], asc[1:4], mem[sel][1:0]};
      desc[idx -: 2] = src;
      src = desc[idx -: 2];
      desc[bitidx] = bitv;
      bitv = desc[bitidx];
    end
  endtask

  initial begin
    desc = 8'hA5; asc = 8'hD2;
    mem[2] = 8'h11; mem[3] = 8'h22; mem[4] = 8'h33;
    mem[5] = 8'h44; mem[6] = 8'h55;
    src = 8'hF0; bitv = 1'b0;
    sel = 3'd4; idx = 4'd1; bitidx = 4'd2;
    run;

    desc = 8'hA5; asc = 8'hD2;
    mem[2] = 8'h11; mem[3] = 8'h22; mem[4] = 8'h33;
    mem[5] = 8'h44; mem[6] = 8'h55;
    src = 8'hF0; bitv = 1'b0;
    sel = 3'd4; idx = 4'd1; bitidx = 4'd2;
    $issue4292_check(1);

    desc = 8'h96; asc = 8'hE1;
    mem[2] = 8'h0A; mem[3] = 8'h1B; mem[4] = 8'h2C;
    mem[5] = 8'h3D; mem[6] = 8'h4E;
    src = 8'h77; bitv = 1'b1;
    sel = 3'd5; idx = 4'd2; bitidx = 4'd3;
    $issue4292_check(2);

    sel = 3'bx; idx = 4'bx; bitidx = 4'bx;
    $issue4292_check(3);

    sel = 3'd7; idx = 4'd10; bitidx = 4'd8;
    $issue4292_check(4);

    $issue4292_finish;
    $finish(0);
  end
endmodule
