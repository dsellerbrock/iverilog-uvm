module t;
  typedef struct packed { logic p; logic n; } ps_t;
  typedef union packed { logic [1:0] v; logic [1:0] p; } pu_t;
  ps_t s;
  ps_t sx;
  pu_t u;
  pu_t ux;
  wire ps_t sn = '{1, 0};
  wire pu_t un = 2'b10;
  logic [1:0][0:0] pa;
  initial begin
    s = '{1, 0};
    u = 2'b10;
    pa = '0;
    if ($isunknown(s) || $countones(s) != 1 || $onehot(s) != 1 || $onehot0(s) != 1)
      $fatal(1, "bad struct");
    if ($isunknown(u) || $countones(u) != 1 || $onehot(u) != 1 || $onehot0(u) != 1)
      $fatal(1, "bad union");
    if ($isunknown(sn) || $countones(sn) != 1 || $onehot(sn) != 1)
      $fatal(1, "bad struct net");
    if ($isunknown(un) || $countones(un) != 1 || $onehot(un) != 1)
      $fatal(1, "bad union net");
    if ($isunknown(pa) || $countones(pa) != 0 || $onehot0(pa) != 1)
      $fatal(1, "bad packed array");
    sx = '{1'bx, 0};
    ux = 2'bx0;
    if (!$isunknown(sx) || !$isunknown(ux))
      $fatal(1, "bad unknown");
    $display("ok 1");
    $display("PASSED");
  end
endmodule
