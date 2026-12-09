// IEEE 1800 §4.9.5: an enabled bidirectional switch connecting
// user-defined nets resolves them as if they were a single net, so the
// user resolver must see the combined original drivers of every net in
// the enabled connected component.
//
// Pre-fix: each endpoint nexus resolved only its own drivers, so with
// a=1 and b=0 joined by tranif1 the XOR resolver saw {1} and {0}
// separately and the island propagated x into both nets.
`timescale 1ns/1ps

module top;
  function automatic logic resolve(input logic drivers[]);
    logic result;
    result = 0;
    foreach (drivers[i]) result ^= drivers[i];
    return result;
  endfunction
  nettype logic nt with resolve;

  // Case 1: two nets joined by a controlled switch (issue repro).
  nt a, b;
  nt c;                 // control: two drivers on one net
  logic en = 0;
  assign a = 1'b1;
  assign b = 1'b0;
  assign c = 1'b1;
  assign c = 1'b0;
  tranif1 t1(a, b, en);

  // Case 2: same, with the switch terminals reversed.
  nt d, e;
  tranif1 t2(e, d, en);
  assign d = 1'b1;
  assign e = 1'b0;

  // Case 3: three nets joined by two switches; the whole enabled
  // component must resolve together: drivers {1,0,1} XOR to 0.
  nt f, g, h;
  tranif1 t3(f, g, en);
  tranif1 t4(g, h, en);
  assign f = 1'b1;
  assign g = 1'b0;
  assign h = 1'b1;

  // Control: ordinary wire through a switch keeps plain behavior.
  wire w1 = 1'b1;
  wire w2;
  tranif1 t5(w1, w2, en);

  initial begin
    #1;
    if (c !== 1'b1 || a !== 1'b1 || b !== 1'b0
        || d !== 1'b1 || e !== 1'b0
        || f !== 1'b1 || g !== 1'b0 || h !== 1'b1
        || w2 !== 1'bz) begin
      $fatal(1, "switch-off c=%b a=%b b=%b d=%b e=%b f=%b g=%b h=%b w2=%b",
             c, a, b, d, e, f, g, h, w2);
    end
    en = 1;
    #1;
    if (a !== 1'b1 || b !== 1'b1
        || d !== 1'b1 || e !== 1'b1
        || f !== 1'b0 || g !== 1'b0 || h !== 1'b0
        || w2 !== 1'b1) begin
      $fatal(1, "switch-on a=%b b=%b d=%b e=%b f=%b g=%b h=%b w2=%b",
             a, b, d, e, f, g, h, w2);
    end
    $display("PASS: user-defined nets across tran switches resolve as one net");
    $finish;
  end
endmodule
