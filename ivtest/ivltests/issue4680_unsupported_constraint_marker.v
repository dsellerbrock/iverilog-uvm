typedef struct packed { bit [3:0] part; bit [7:0] addr; } op_t;
class cfg;
  rand op_t op;
  rand bit [3:0] fractions;
  constraint k {
    solve fractions before op.addr;
    op.addr > 8'd10;
  }
endclass
module issue4680_unsupported_constraint_marker;
  initial begin
    cfg c;
    c = new;
    if (c.randomize()) $display("FAILED randomize succeeded");
    else $display("PASSED");
  end
endmodule
