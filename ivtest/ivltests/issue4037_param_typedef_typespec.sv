// IEEE 1800-2017/2023 37.26/37.28: value parameter typespecs preserve
// typedef aliases, enums, and packed struct/union members.
package issue4037_pkg;
  typedef byte base_t;
  typedef base_t alias_t;
  typedef enum logic [3:0] { RED = 4'h2, GREEN = 4'h9 } color_t;
  typedef struct packed { logic [1:0] hi; bit lo; } ps_t;
  typedef union packed { logic [3:0] b; bit [3:0] n; } pu_t;
endpackage

module issue4037_param_typedef_typespec;
  import issue4037_pkg::*;
  localparam alias_t P = 8'hA5;
  localparam color_t E = GREEN;
  localparam ps_t S = 3'b101;
  localparam pu_t U = 4'b0110;
  initial #1 $finish;
endmodule
