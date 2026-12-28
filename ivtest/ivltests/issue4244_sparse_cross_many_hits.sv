// Issue #4244 (IEEE 1800-2017/2023 19.5.1, 19.6.1, 19.11.2): every
// logical cross tuple matched by one sample is counted, including tuples
// past the old 65536-hit cutoff.
`define Z8 0,0,0,0,0,0,0,0
`define Z64 `Z8,`Z8,`Z8,`Z8,`Z8,`Z8,`Z8,`Z8
`define Z256 `Z64,`Z64,`Z64,`Z64

module issue4244_sparse_cross_many_hits;
  int va, vb;
  int failures = 0;

  covergroup cg(int zero);
    option.per_instance = 1;
    ca: coverpoint va {
      bins z[257] = {`Z256, zero};
      bins one = {1};
    }
    cb: coverpoint vb {
      bins z[257] = {`Z256, zero};
      bins one = {1};
    }
    x: cross ca, cb { option.at_least = 2; }
  endgroup

  task automatic check(string what, real got, real want);
    if (got < want - 1.0e-7 || got > want + 1.0e-7) begin
      $display("FAILED %s = %0.10f, want %0.10f", what, got, want);
      failures += 1;
    end
  endtask

  cg c = new(0);
  initial begin
    va = 0; vb = 0;
    c.sample();
    check("after first sample", c.x.get_inst_coverage(), 0.0);
    c.sample();
    check("after second sample", c.x.get_inst_coverage(),
          100.0 * 66049 / 66564);
    va = 0; vb = 1;
    c.sample();
    c.sample();
    va = 1; vb = 0;
    c.sample();
    c.sample();
    va = 1; vb = 1;
    c.sample();
    c.sample();
    check("after all samples", c.x.get_inst_coverage(), 100.0);
    if (failures == 0) $display("PASSED");
  end
endmodule

`undef Z256
`undef Z64
`undef Z8
