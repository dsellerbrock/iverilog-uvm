// IEEE 1800-2017/2023 37.26/37.28: value parameter typespecs preserve
// packed array dimensions, typedef boundaries, and element types.
package issue4038_pkg;
  typedef struct packed { logic [1:0] v; bit b; } leaf_t;
  typedef leaf_t [2:0] inner_t;
  typedef inner_t [1:4] outer_t;
  typedef outer_t outer_alias_t;
  typedef logic [7:0] octet_t;
  typedef octet_t [1:0] pair_t;
endpackage

module issue4038_param_packed_typespec;
  import issue4038_pkg::*;
  localparam logic [2:3][1:-1] D = 6'h15;
  localparam outer_t P = 36'h123456789;
  localparam outer_alias_t A = 36'hABCDEF012;
  localparam pair_t Q = 16'hA5C3;
  initial #1 $finish;
endmodule
