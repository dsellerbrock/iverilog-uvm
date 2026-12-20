// IEEE 1800-2017 37.74 / 2023 37.76: whole-net alias statements expose
// ordered operands, source location, scope and the shared RHS through VPI.
module alias_free;
  wire u, v;
endmodule

module top;
  reg [3:0] drive;
  wire [3:0] a, b;
  assign a = drive;
  alias a = b;

  wire [3:0] c, d, e, f;
  assign f = drive;
  alias c = d = e = f;

  wire [3:0] g, h;
`line 123 "alias_remap.sv" 0
  alias g = h;
`line 1 "issue4355_vpi_alias_stmt.sv" 0

  genvar i;
  generate
    for (i = 0; i < 2; i = i + 1) begin : gen
      wire p, q;
      alias p = q;
    end
  endgenerate

  wire #1 da, db;
  assign da = drive;
  alias da = db;

  wire t1a, t1b;
  tran t1 (t1a, t1b);

  alias_free u_free();

  initial begin
    drive = 4'h5;
    #1;
    if (b !== 4'h5 || c !== 4'h5 || d !== 4'h5 || e !== 4'h5)
      $fatal(1, "issue4355 alias propagation failed at 5");
    drive = 4'hA;
    #1;
    if (b !== 4'hA || c !== 4'hA || d !== 4'hA || e !== 4'hA)
      $fatal(1, "issue4355 alias propagation failed at A");
    $issue4355_check;
    $issue4355_finish;
    $finish(0);
  end
endmodule
