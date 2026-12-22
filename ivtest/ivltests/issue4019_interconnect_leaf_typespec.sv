/* Connected leaf typespecs on indexed interconnect views
   (IEEE 1800-2023 37.16 detail 13, 37.24 detail 1; #4019, part 4 of #3566). */

typedef enum logic [0:0] { IDLE = 1'b0, ACTIVE = 1'b1 } state_t;
typedef struct packed { logic plain; state_t mode; } mixed_t;

module driver(output wire logic plain_out, output wire state_t enum_out);
  assign plain_out = 1'b0;
  assign enum_out = ACTIVE;
endmodule

module pack_driver(output wire mixed_t data);
  assign data = {1'b0, ACTIVE};
endmodule

module interconnect_alias(input interconnect [0:1] alias_bus);
endmodule

module mixed_sink(input wire [4:3][-1:0] whole [-2:-1][5:3]);
endmodule

module top;
  interconnect [1:0] bus;
  interconnect [1:0] struct_bus;
  interconnect [4:3][-1:0] mixed_rank [-2:-1][5:3];

  driver drv(.plain_out(bus[0]), .enum_out(bus[1]));
  interconnect_alias ialias(.alias_bus(bus));
  pack_driver pdriver(.data(struct_bus));
  mixed_sink msink(.whole(mixed_rank));

  initial #1 $probe4019;
endmodule
