`line 1 "issue3946_toggle.sv" 0

module issue3946_toggle_var;
  typedef struct { logic [1:0] data; logic flag; } s_t;
  s_t v;
endmodule

module issue3946_toggle_copy;
  typedef struct { logic [1:0] data; logic flag; } s_t;
  s_t src, dst;
endmodule

module issue3946_toggle_net(input logic [1:0] data, input logic flag);
  typedef struct { logic [1:0] data; logic flag; } s_t;
  wire s_t n;
  assign n.data = data;
  assign n.flag = flag;
endmodule

module issue3946_toggle_force;
  typedef struct { logic [1:0] data; logic flag; } s_t;
  s_t s;
endmodule

module issue3946_toggle_union;
  typedef union { logic [1:0] a; logic b; logic [1:0] c; } u_t;
  u_t u;
endmodule

`define CTL(op, scope, target) $coverage_control(op, `SV_COV_TOGGLE, scope, target)
`define MAX(scope, target) $coverage_get_max(`SV_COV_TOGGLE, scope, target)
`define HITS(scope, target) $coverage_get(`SV_COV_TOGGLE, scope, target)
`define M `SV_COV_MODULE
`define H `SV_COV_HIER
`define EXPECT(expr, wanted, label) \
  if ((expr) !== (wanted)) $fatal(1, "%s: expected %0d", label, wanted);

module issue3946_toggle;
  logic [1:0] nd = 0;
  logic nf = 0;
  issue3946_toggle_var v();
  issue3946_toggle_copy c();
  issue3946_toggle_net n(nd, nf);
  issue3946_toggle_force f();
  issue3946_toggle_union u();

  initial begin
    `EXPECT(`CTL(`SV_COV_CHECK, `M, v), `SV_COV_OK, "var CHECK")
    `EXPECT(`CTL(`SV_COV_CHECK, `M, c), `SV_COV_OK, "copy CHECK")
    `EXPECT(`CTL(`SV_COV_CHECK, `M, n), `SV_COV_OK, "net CHECK")
    `EXPECT(`CTL(`SV_COV_CHECK, `M, f), `SV_COV_OK, "force CHECK")
    `EXPECT(`CTL(`SV_COV_CHECK, `M, u), `SV_COV_OK, "union CHECK")
    `EXPECT(`CTL(`SV_COV_CHECK, `H, $root), `SV_COV_OK, "root CHECK")
    `EXPECT(`MAX(`M, v), 3, "var max")
    `EXPECT(`MAX(`M, c), 6, "copy max")
    `EXPECT(`MAX(`M, n), 6, "net max")
    `EXPECT(`MAX(`M, f), 3, "force max")
    `EXPECT(`MAX(`M, u), 2, "union max")
    `EXPECT(`MAX(`H, $root), 23, "root max")
    `EXPECT(`HITS(`M, v), 0, "var initial hits")
    `EXPECT(`HITS(`M, c), 0, "copy initial hits")
    `EXPECT(`HITS(`M, n), 0, "net initial hits")
    `EXPECT(`HITS(`M, f), 0, "force initial hits")
    `EXPECT(`HITS(`M, u), 0, "union initial hits")
    `EXPECT(`HITS(`H, $root), 0, "root initial hits")

    v.v.data = 2'b01;
    #1;
    `EXPECT(`HITS(`M, v), 0, "var first member write")
    v.v.data = 2'b10;
    #1;
    `EXPECT(`HITS(`M, v), 2, "var data member toggles")
    v.v.flag = 1'b1;
    #1;
    `EXPECT(`HITS(`M, v), 2, "var flag one polarity")
    v.v.flag = 1'b0;
    #1;
    `EXPECT(`MAX(`M, v), 3, "var max stays fixed")
    `EXPECT(`HITS(`M, v), 3, "var flag member toggles")

    c.src.data = 2'b01;
    c.src.flag = 1'b0;
    #1;
    `EXPECT(`HITS(`M, c), 0, "copy source first write")
    c.dst = c.src;
    #1;
    `EXPECT(`HITS(`M, c), 0, "copy source value into destination")
    c.dst.data = 2'b10;
    #1;
    `EXPECT(c.dst.data, 2'b10, "destination member updated")
    `EXPECT(c.src.data, 2'b01, "destination write isolated from source")
    `EXPECT(`HITS(`M, c), 2, "destination data member toggles")
    c.src.data = 2'b10;
    c.src.flag = 1'b1;
    #1;
    `EXPECT(`HITS(`M, c), 5, "source member toggles")
    c.dst = c.src;
    #1;
    `EXPECT(`MAX(`M, c), 6, "copy max stays fixed")
    `EXPECT(`HITS(`M, c), 6, "whole struct copy toggles destination flag")

    nd = 2'b01;
    nf = 1'b0;
    #1;
    `EXPECT(`HITS(`M, n), 2, "net data bit zero toggles")
    nd = 2'b10;
    #1;
    `EXPECT(`HITS(`M, n), 4, "net data bit one toggles")
    nf = 1'b1;
    #1;
    `EXPECT(n.n.data, 2'b10, "net data member value")
    `EXPECT(n.n.flag, 1'b1, "net flag member value")
    `EXPECT(`MAX(`M, n), 6, "net max stays fixed")
    `EXPECT(`HITS(`M, n), 6, "net flag toggles")

    f.s.data = 2'b01;
    #1;
    `EXPECT(`HITS(`M, f), 0, "force first write")
    force f.s.data = 2'b10;
    #1;
    `EXPECT(f.s.data, 2'b10, "forced member value")
    `EXPECT(`HITS(`M, f), 2, "forced member write toggles")
    f.s.data = 2'b01;
    #1;
    `EXPECT(f.s.data, 2'b10, "blocked write keeps forced value")
    `EXPECT(`HITS(`M, f), 2, "blocked member write does not sample")
    release f.s.data;
    #1;
    f.s.data = 2'b01;
    #1;
    `EXPECT(f.s.data, 2'b01, "released member accepts write")
    `EXPECT(`HITS(`M, f), 2, "released write adds no already covered bit")
    force f.s.flag = 1'b1;
    #1;
    `EXPECT(f.s.flag, 1'b1, "forced flag value")
    `EXPECT(`HITS(`M, f), 2, "forced flag one polarity")
    force f.s.flag = 1'b0;
    #1;
    `EXPECT(f.s.flag, 1'b0, "forced flag change value")
    `EXPECT(`MAX(`M, f), 3, "force max stays fixed")
    `EXPECT(`HITS(`M, f), 3, "forced flag both polarities")
    release f.s.flag;
    #1;

    u.u.a = 2'b01;
    #1;
    `EXPECT(`HITS(`M, u), 0, "union first member write")
    u.u.a = 2'b10;
    #1;
    `EXPECT(`HITS(`M, u), 2, "union aliased bits counted once")
    u.u.b = 1'b0;
    #1;
    `EXPECT(`HITS(`M, u), 2, "union partial member write shares backing bits")
    u.u.c = 2'b11;
    #1;
    `EXPECT(`MAX(`M, u), 2, "union max stays fixed")
    `EXPECT(`HITS(`M, u), 2, "union wide alias adds no duplicate max")

    `EXPECT(`MAX(`H, $root), 23, "root max stays fixed")
    `EXPECT(`HITS(`H, $root), 23, "root fully covered")

    $display("PASSED");
  end
endmodule

`undef CTL
`undef MAX
`undef HITS
`undef M
`undef H
`undef EXPECT
