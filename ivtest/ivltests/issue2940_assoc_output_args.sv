// Issue #2940: output arguments that select an associative-array element
// store the value. IEEE 1800-2023 21.6 ($value$plusargs), 21.3.4.3 ($sscanf)
// and 13.5.2 (output arguments) require the named variable to be updated.
// Covers module-level and class-property associative arrays with integral
// and string keys, missing-key creation, and real/string element values.
module issue2940_assoc_output_args;
  class c_t;
    int aa[int];
    int sa[string];
    real ra[int];
    string rs[int];
  endclass
  int aa[int];
  int sa[string];
  real ra[int];
  string rs[int];
  c_t c;
  int ok_a, ok_n, ok_s, ok_ca, ok_cn, ok_cs, ok_miss, n, failed = 0;
  initial begin
    aa[5] = 55;
    sa["x"] = 1;
    c = new;
    c.aa[5] = 55;
    c.sa["x"] = 1;
    c.ra[3] = 1.0;
    c.rs[3] = "old";
    ok_a = $value$plusargs("A=%d", aa[5]);
    ok_n = $value$plusargs("N=%d", aa[6]);
    ok_s = $value$plusargs("S=%d", sa["x"]);
    ok_ca = $value$plusargs("CA=%d", c.aa[5]);
    ok_cn = $value$plusargs("CN=%d", c.aa[7]);
    ok_cs = $value$plusargs("CS=%d", c.sa["x"]);
    ok_miss = $value$plusargs("MISSING=%d", aa[8]);
    n = $sscanf("2.5", "%f", ra[3]);
    n += $sscanf("4.5", "%f", c.ra[3]);
    n += $sscanf("new", "%s", rs[3]);
    n += $sscanf("cnew", "%s", c.rs[3]);
    if (ok_a != 1 || aa[5] != 66) begin
      $display("FAILED: aa[5] = %0d (ok=%0d)", aa[5], ok_a); failed++;
    end
    if (ok_n != 1 || aa[6] != 67 || aa.num() != 2) begin
      $display("FAILED: aa[6] = %0d num=%0d (ok=%0d)", aa[6], aa.num(), ok_n); failed++;
    end
    if (ok_s != 1 || sa["x"] != 2) begin
      $display("FAILED: sa[x] = %0d (ok=%0d)", sa["x"], ok_s); failed++;
    end
    if (ok_ca != 1 || c.aa[5] != 66) begin
      $display("FAILED: c.aa[5] = %0d (ok=%0d)", c.aa[5], ok_ca); failed++;
    end
    if (ok_cn != 1 || c.aa[7] != 68 || c.aa.num() != 2) begin
      $display("FAILED: c.aa[7] = %0d num=%0d (ok=%0d)", c.aa[7],
               c.aa.num(), ok_cn); failed++;
    end
    if (ok_cs != 1 || c.sa["x"] != 3) begin
      $display("FAILED: c.sa[x] = %0d (ok=%0d)", c.sa["x"], ok_cs); failed++;
    end
    if (ok_miss != 0 || aa.exists(8)) begin
      $display("FAILED: missing plusarg created aa[8] (ok=%0d)", ok_miss); failed++;
    end
    if (n != 4 || ra[3] != 2.5 || c.ra[3] != 4.5
        || rs[3] != "new" || c.rs[3] != "cnew") begin
      $display("FAILED: n=%0d ra=%f cra=%f rs=%s crs=%s", n, ra[3],
               c.ra[3], rs[3], c.rs[3]); failed++;
    end
    $display("aa=%0d %0d sa=%0d ca=%0d %0d csa=%0d ra=%f cra=%f rs=%s crs=%s",
             aa[5], aa[6], sa["x"], c.aa[5], c.aa[7], c.sa["x"],
             ra[3], c.ra[3], rs[3], c.rs[3]);
    if (failed == 0) $display("PASSED");
  end
endmodule
