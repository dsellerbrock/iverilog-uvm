// IEEE 1800-2017/2023 7.4.5, 7.6, 10.4.1: a blocking assignment to a
// runtime-indexed fixed unpacked-array property slice evaluates the receiver
// and selector once, checks each destination word, and evaluates the RHS
// elements once in left-to-right order.
class holder_t;
  logic [3:0] a[5];
  real r[5];
  string s[5];
endclass

module issue3811_property_runtime_slice_assign;
  holder_t holders[2];
  holder_t h;
  int calls;
  int pickv;
  int base;
  logic [3:0] basex;

  function automatic int pick();
    calls++;
    return pickv;
  endfunction

  function automatic logic [3:0] side(input logic [3:0] v);
    calls++;
    return v;
  endfunction

  initial begin
    holders[0] = new;
    holders[1] = new;
    h = new;
    pickv = 1;
    calls = 0;
    holders[0].a[0] = 4'h8; holders[0].a[1] = 4'h9;
    holders[0].a[2] = 4'ha; holders[0].a[3] = 4'hb; holders[0].a[4] = 4'hc;
    holders[1].a[0] = 4'h1; holders[1].a[1] = 4'h2;
    holders[1].a[2] = 4'h3; holders[1].a[3] = 4'h4; holders[1].a[4] = 4'h5;
    base = 1;
    holders[pick()].a[base+:2] = '{holders[1].a[2], holders[1].a[1]};
    $display("RED calls=%0d h0=%h%h%h%h%h h1=%h%h%h%h%h", calls,
      holders[0].a[0], holders[0].a[1], holders[0].a[2],
      holders[0].a[3], holders[0].a[4],
      holders[1].a[0], holders[1].a[1], holders[1].a[2],
      holders[1].a[3], holders[1].a[4]);

    for (int i = 0; i < 5; i++) begin
      h.r[i] = i + 0.5;
      h.s[i] = "x";
    end
    base = 1;
    h.r[base+:2] = '{1.25, 2.5};
    $display("REAL r=%0.2f|%0.2f|%0.2f|%0.2f", h.r[0], h.r[1], h.r[2], h.r[3]);
    base = 1;
    h.s[base+:2] = '{"p", "q"};
    $display("STRING s=%s|%s|%s|%s|%s", h.s[0], h.s[1], h.s[2], h.s[3], h.s[4]);

    calls = 0;
    for (int i = 0; i < 5; i++) h.a[i] = i;
    base = 4;
    h.a[base+:2] = '{4'hC, side(4'hD)};
    $display("PARTIAL calls=%0d a=%h%h%h%h%h", calls,
      h.a[0], h.a[1], h.a[2], h.a[3], h.a[4]);
    base = -1;
    h.a[base+:2] = '{side(4'hE), side(4'hF)};
    $display("NEG calls=%0d a=%h%h%h%h%h", calls,
      h.a[0], h.a[1], h.a[2], h.a[3], h.a[4]);
    basex = 4'bx;
    h.a[basex+:2] = '{side(4'h1), side(4'h2)};
    $display("XBASE calls=%0d a=%h%h%h%h%h", calls,
      h.a[0], h.a[1], h.a[2], h.a[3], h.a[4]);
    calls = 0;
    h.a[2+:2] = '{4'h1, 4'h2};
    $display("CONST calls=%0d a=%h%h%h%h%h", calls,
      h.a[0], h.a[1], h.a[2], h.a[3], h.a[4]);
    $display("PASS");
  end
endmodule
