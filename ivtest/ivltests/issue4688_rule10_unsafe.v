module t; typedef struct { string name; string q; } arb_t;
  arb_t a[2] = { '{ name: "h0", q: "r0" }, '{ name: "h1", q: "r1" } };
  initial $display("ok %s %s", a[0].name, a[1].q); endmodule
