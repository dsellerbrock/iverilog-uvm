// IEEE 1800-2017 18.5.4/18.5.6 (2023 18.5.3/18.5.6): a large-range dist
// guarded by an implication with a handle-selected subject must compile and
// randomize on both active and inactive guard fibers.
class r;
  rand bit [31:0] addr;
  rand bit k;
endclass

module t;
  r req = new;
  bit cb = 0;
  int ok = 1;
  initial begin
    repeat (4)
      if (!req.randomize() with {
        (!cb && (req.k == 1)) -> req.addr dist {
          [0:63] :/ 1, [64:32'hffffffbf] :/ 20,
          [32'hffffffc0:32'hffffffff] :/ 1 };
      }) ok = 0;
    if (!req.randomize() with { req.k == 0; req.addr == 32'h12345678; })
      ok = 0;
    if (!req.randomize() with { req.k == 1; req.addr == 0; }) ok = 0;
    if (!req.randomize() with { req.k == 1; req.addr == 64; }) ok = 0;
    if (!req.randomize() with { req.k == 1; req.addr == 32'hffffffbf; })
      ok = 0;
    if (!req.randomize() with { req.k == 1; req.addr == 32'hffffffc0; })
      ok = 0;
    if (!req.randomize() with { req.k == 1; req.addr == 32'hffffffff; })
      ok = 0;
    $display("case2 %0d", ok);
    if (ok == 1) $display("PASSED");
  end
endmodule
