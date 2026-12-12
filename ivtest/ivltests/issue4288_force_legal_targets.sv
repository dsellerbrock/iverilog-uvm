// Issue #4288 positive controls: IEEE 1800-2023 10.6.2 still allows force
// and release of a whole variable, of an unpacked-struct member, and of a
// constant select of a net. Rejecting packed-struct members of variables
// must not disturb these legal targets.

typedef struct packed { logic [1:0] a, b; } packed_t;
typedef struct { logic a; logic [1:0] b; } unpacked_t;

module issue4288_force_legal_targets;
  packed_t whole;
  unpacked_t loose;
  wire packed_t net_struct;
  wire [3:0] net_vec;
  packed_t net_drive;
  logic [3:0] vec_drive;

  assign net_struct = net_drive;
  assign net_vec = vec_drive;

  int errors = 0;

  initial begin
    net_drive = '0;
    vec_drive = 4'b0000;

    force whole = '{a: 2'b01, b: 2'b10};
    force loose.a = 1'b1;
    force loose.b = 2'b11;
    force net_struct.a = 2'b01;
    force net_vec[2:1] = 2'b11;

    #1;
    if (whole.a !== 2'b01 || whole.b !== 2'b10) begin
      errors += 1;
      $display("FAILED whole variable %p", whole);
    end
    if (loose.a !== 1'b1 || loose.b !== 2'b11) begin
      errors += 1;
      $display("FAILED unpacked members a=%b b=%b", loose.a, loose.b);
    end
    if (net_struct.a !== 2'b01) begin
      errors += 1;
      $display("FAILED net struct member a=%b", net_struct.a);
    end
    if (net_vec !== 4'b0110) begin
      errors += 1;
      $display("FAILED net vector select %b", net_vec);
    end

    release whole;
    release loose.a;
    release loose.b;
    release net_struct.a;
    release net_vec[2:1];

    #1;
    if (net_vec !== 4'b0000) begin
      errors += 1;
      $display("FAILED net vector after release %b", net_vec);
    end
    if (net_struct.a !== 2'b00) begin
      errors += 1;
      $display("FAILED net struct after release a=%b", net_struct.a);
    end

    if (errors != 0) $fatal(1, "FAILED: %0d checks", errors);
    $display("PASSED");
  end
endmodule
