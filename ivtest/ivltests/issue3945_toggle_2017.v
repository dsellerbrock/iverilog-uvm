`line 1 "issue3945_toggle.sv" 0

module issue3945_toggle_auto;
  task automatic work(input logic [1:0] v);
    logic [1:0] local_v;
    logic [1:0] local_a [0:1];
    bit [1:0] bits [0:1];
    begin
      if (local_v !== 2'bxx || local_a[0] !== 2'bxx || local_a[1] !== 2'bxx
          || bits[0] !== 2'b00 || bits[1] !== 2'b00)
        $fatal(1, "automatic locals are not fresh at entry");
      #1;
      if (local_v !== 2'bxx || local_a[0] !== 2'bxx || local_a[1] !== 2'bxx
          || bits[0] !== 2'b00 || bits[1] !== 2'b00)
        $fatal(1, "concurrent activation overwrote automatic locals");
      local_v = v;
      local_v[1] = v[0];
      local_a[0] = v;
      local_a[1] = ~v;
      local_a[1][0] = v[0];
      bits[0][0] = v[0];
      #1;
    end
  endtask
endmodule

module issue3945_toggle_ref;
  task automatic inner(ref logic [1:0] r);
    begin
      r = 2'b10;
      r[0] = 1'b1;
    end
  endtask

  task automatic outer(input logic [1:0] v);
    logic [1:0] local_v;
    begin
      local_v = v;
      inner(local_v);
    end
  endtask
endmodule

`define CTL(op, scope, target) $coverage_control(op, `SV_COV_TOGGLE, scope, target)
`define MAX(scope, target) $coverage_get_max(`SV_COV_TOGGLE, scope, target)
`define HITS(scope, target) $coverage_get(`SV_COV_TOGGLE, scope, target)
`define M `SV_COV_MODULE
`define H `SV_COV_HIER
`define EXPECT(expr, wanted, label) \
  if ((expr) !== (wanted)) $fatal(1, "%s: expected %0d", label, wanted);

module issue3945_toggle;
  issue3945_toggle_auto a();
  issue3945_toggle_auto b();
  issue3945_toggle_ref r();

  initial begin
    `EXPECT(`CTL(`SV_COV_CHECK, `M, a), `SV_COV_OK, "auto a CHECK")
    `EXPECT(`CTL(`SV_COV_CHECK, `M, b), `SV_COV_OK, "auto b CHECK")
    `EXPECT(`CTL(`SV_COV_CHECK, `M, r), `SV_COV_OK, "ref CHECK")
    `EXPECT(`CTL(`SV_COV_CHECK, `H, $root), `SV_COV_OK, "root CHECK")
    `EXPECT(`MAX(`M, a), 12, "auto a max")
    `EXPECT(`MAX(`M, b), 12, "auto b max")
    `EXPECT(`MAX(`M, r), 4, "ref max omits forwarding slot")
    `EXPECT(`MAX(`H, $root), 28, "root max")
    `EXPECT(`HITS(`M, a), 0, "auto a initial hits")
    `EXPECT(`HITS(`M, b), 0, "auto b initial hits")
    `EXPECT(`HITS(`M, r), 0, "ref initial hits")

    fork
      a.work(2'b01);
      a.work(2'b10);
    join
    `EXPECT(`MAX(`M, a), 12, "auto a max stays fixed")
    `EXPECT(`HITS(`M, a), 9, "two activations cover exact bits")
    `EXPECT(`HITS(`M, b), 0, "untouched sibling stays at zero")

    a.work(2'b01);
    `EXPECT(`MAX(`M, a), 12, "recycled activation keeps max")
    `EXPECT(`HITS(`M, a), 9, "recycled activation adds no bits")

    `EXPECT(`CTL(`SV_COV_STOP, `M, a), `SV_COV_OK, "stop auto a")
    a.work(2'b01);
    `EXPECT(`HITS(`M, a), 9, "stopped instance keeps frozen hits")
    b.work(2'b01);
    `EXPECT(`HITS(`M, a), 9, "stopped instance is isolated")
    `EXPECT(`HITS(`M, b), 3, "sibling collects while a is stopped")

    `EXPECT(`CTL(`SV_COV_RESET, `M, a), `SV_COV_OK, "reset auto a")
    `EXPECT(`MAX(`M, a), 12, "reset preserves max")
    `EXPECT(`HITS(`M, a), 0, "reset clears only a")
    `EXPECT(`HITS(`M, b), 3, "reset leaves sibling b unchanged")
    `EXPECT(`CTL(`SV_COV_START, `M, a), `SV_COV_OK, "start auto a")
    `EXPECT(`CTL(`SV_COV_CHECK, `M, a), `SV_COV_OK, "restarted a CHECK")
    a.work(2'b01);
    `EXPECT(`HITS(`M, a), 3, "restarted instance collects fresh hits")
    `EXPECT(`HITS(`M, b), 3, "sibling b stays unchanged")

    `EXPECT(`HITS(`M, r), 0, "ref hits before call")
    r.outer(2'b01);
    `EXPECT(`MAX(`M, r), 4, "ref max stays fixed")
    `EXPECT(`HITS(`M, r), 2, "ref write attributed to actual local")

    $display("PASSED");
  end
endmodule

`undef CTL
`undef MAX
`undef HITS
`undef M
`undef H
`undef EXPECT
