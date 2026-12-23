/* Named packed-array typespecs on variables (IEEE 1800-2017 37.23,
   IEEE 1800-2023 37.25 details 1, 6, and 8-10). */
package issue4055_pkg;
  typedef logic [7:0] octet;
  typedef octet [1:0] pair;
  typedef pair pair_alias;
  typedef struct packed { int i; bit b; } leaf_t;
  typedef leaf_t [1:0] inner_t;
  typedef inner_t [3:0] outer_t;
  typedef outer_t outer_alias;
endpackage

module issue4055_packed_variable_typespec;
  import issue4055_pkg::*;
  pair_alias p;
  outer_t q;
  outer_alias qa;

  initial begin
    p = 16'hA5C3;
    q = '0;
    qa = '0;
    p[1] = 8'h3C;
    p[0] = 8'hF1;
    q[2][1].i = 32'h12345678;
    if (p[1] !== 8'h3C || p[0] !== 8'hF1 ||
        q[2][1].i !== 32'h12345678 || q[2][1].b !== 1'b0)
      $display("VALUE_FAIL");
    #1 $finish(0);
  end
endmodule
