// IEEE 1800-2023 11.4.1/11.4.2: increment/decrement expressions on
// class-property associative elements and compound assignment on nested
// associative arrays.
module issue3102_assoc_incdec_compound;
  class C;
    int pm[int];
    int pms[string];
    real rp[int];
    int nm[string][int];
  endclass
  class K;
  endclass
  C c;
  K kk;
  int v;
  int om[K];
  int nm[string][int];
  real rv;

  initial begin
    c = new;
    kk = new;
    c.pm[1] = 10;
    v = c.pm[1]++;
    $display("PROP_POST %0d %0d", v, c.pm[1]);
    v = ++c.pm[1];
    $display("PROP_PRE %0d %0d", v, c.pm[1]);
    v = c.pm[1]--;
    $display("PROP_DEC %0d %0d", v, c.pm[1]);
    c.pms["x"] = 5;
    v = c.pms["x"]++;
    $display("PROP_STR %0d %0d", v, c.pms["x"]);
    c.rp[1] = 2.5;
    rv = c.rp[1]++;
    $display("PROP_REAL %0.1f %0.1f", rv, c.rp[1]);
    om[kk] = 7;
    v = om[kk]++;
    $display("LOCAL_CLASS %0d %0d", v, om[kk]);
    nm["a"][1] = 5;
    nm["a"][1] += 1;
    $display("NESTED_ADD %0d", nm["a"][1]);
    c.nm["k"][3] = 4;
    c.nm["k"][3] *= 3;
    $display("PROP_NESTED %0d", c.nm["k"][3]);
  end
endmodule
