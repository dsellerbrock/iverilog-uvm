/* Typedefs and partial selects of ordinary fixed unpacked nets (#4017;
   IEEE 1800-2017 37.17/37.23; 1800-2023 37.17/37.25). */

typedef logic [7:0] word_t;
typedef word_t table_t [3:0][1:2];
typedef table_t table_alias_t;

module issue4017_child(input wire logic [7:0] port [2:-1]);
endmodule

module issue4017_net_array_typespec;
  wire logic [7:0] bits [1:-2];
  wire word_t words [3:0];
  wire table_t tbl;
  wire table_alias_t tbl_alias;
  wire logic [7:0] port_src [2:-1];
  issue4017_child u(.port(port_src));

  assign bits[1] = 8'h11;
  assign bits[-2] = 8'h22;
  assign words[0] = 8'h33;
  assign words[3] = 8'h44;
  assign tbl[3][1] = 8'h55;
  assign tbl[0][2] = 8'h66;
  assign tbl_alias[2][1] = 8'h77;
  assign port_src[2] = 8'h88;
  assign port_src[-1] = 8'h99;

  initial begin
    #1 $probe4017;
    $display("%h %h %h %h %h %h", bits[1], words[3], tbl[3][1],
             tbl_alias[2][1], port_src[2], u.port[2]);
  end
endmodule
