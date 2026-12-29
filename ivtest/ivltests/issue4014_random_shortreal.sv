// IEEE 1800-2023 6.12/18.4: an unconstrained scalar rand shortreal draws
// from the finite binary32 range, weighted by numeric width, and explicit
// selection, rand_mode(0), replay and rollback keep their 2023 behavior.
class Plain;
  rand shortreal v;
endclass

class Select;
  shortreal s;
  rand bit b;
  function bit do_randomize();
    return randomize(s);
  endfunction
endclass

class Infeasible;
  rand shortreal v;
  rand int k;
  constraint bad { k == 1; k == 2; }
endclass

module tb;
  Plain p;
  Select sel;
  Infeasible inf;
  int bad = 0;
  int pos = 0, neg = 0, outside = 0, nonfinite = 0;
  int buckets[0:7];
  int i;
  logic [31:0] bits, saved;
  real rv, fmax;
  int bidx;

  initial begin
    for (i = 0; i < 8; i = i + 1) buckets[i] = 0;
    fmax = $bitstoshortreal(32'h7f7fffff);

    p = new;
    p.srandom(32'h12345678);
    for (i = 0; i < 800; i = i + 1) begin
      if (!p.randomize()) bad = bad + 1;
      bits = $shortrealtobits(p.v);
      if (bits[30:23] == 8'hff) nonfinite = nonfinite + 1;
      if ($bitstoshortreal(bits) != p.v) bad = bad + 1;
      if (p.v > 0.0) pos = pos + 1;
      if (p.v < 0.0) neg = neg + 1;
      if (p.v >= 1.0 || p.v <= -1.0) outside = outside + 1;
      rv = p.v;
      bidx = $rtoi(((rv + fmax) / (2.0 * fmax)) * 8.0);
      if (bidx < 0) bidx = 0;
      if (bidx > 7) bidx = 7;
      buckets[bidx] = buckets[bidx] + 1;
    end
    if (nonfinite != 0 || pos < 250 || neg < 250 || outside < 650) begin
      $display("FAIL range nonfinite=%0d pos=%0d neg=%0d outside=%0d",
               nonfinite, pos, neg, outside);
      bad = bad + 1;
    end
    for (i = 0; i < 8; i = i + 1) begin
      if (buckets[i] < 50 || buckets[i] > 150) begin
        $display("FAIL bucket[%0d]=%0d", i, buckets[i]);
        bad = bad + 1;
      end
    end

    p.srandom(32'h2468ace1);
    if (!p.randomize()) bad = bad + 1;
    saved = $shortrealtobits(p.v);
    p.srandom(32'h2468ace1);
    if (!p.randomize() || $shortrealtobits(p.v) != saved) begin
      $display("FAIL replay %h %h", saved, $shortrealtobits(p.v));
      bad = bad + 1;
    end

    p.v = 3.25;
    p.v.rand_mode(0);
    if (!p.randomize() || p.v != 3.25) begin
      $display("FAIL rand_mode %g", p.v);
      bad = bad + 1;
    end
    p.v.rand_mode(1);

    sel = new;
    sel.b = 1'b1;
    sel.srandom(32'h13579bdf);
    if (!sel.do_randomize() || sel.b !== 1'b1) begin
      $display("FAIL selection b=%b", sel.b);
      bad = bad + 1;
    end
    bits = $shortrealtobits(sel.s);
    if (bits[30:23] == 8'hff || $bitstoshortreal(bits) != sel.s
        || (sel.s < 1.0 && sel.s > -1.0)) begin
      $display("FAIL selection shortreal %g bits=%h", sel.s, bits);
      bad = bad + 1;
    end

    inf = new;
    inf.v = 1.25;
    inf.k = 9;
    if (inf.randomize() !== 0 || inf.v != 1.25 || inf.k != 9) begin
      $display("FAIL rollback v=%g k=%0d", inf.v, inf.k);
      bad = bad + 1;
    end

    if (bad == 0) $display("PASS");
    else $fatal(1, "%0d checks failed", bad);
  end
endmodule
