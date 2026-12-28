// IEEE 1800-2023 18.4/18.6: bounded scalar shortreal constraints use the
// binary32 representable domain, including inline bounds, singleton values,
// frozen state, infeasible intervals and midpoint-cell sampling around 1.0.
class ShortRange;
  rand shortreal v;
  rand int k;
  constraint c { v inside {[1.0:2.0]}; k == 7; }
endclass

class CrossOne;
  rand shortreal v;
  constraint c {
    v inside {[0.999999940395355224609375:1.00000011920928955078125]};
  }
endclass

class Singleton;
  rand shortreal v;
  constraint c { v inside {[1.25:1.25]}; }
endclass

class Infeasible;
  rand shortreal v;
  rand int k;
  int post_calls;
  function new(); post_calls = 0; endfunction
  function void post_randomize(); post_calls++; endfunction
  constraint c { v > 1.0; v < 1.00000011920928955078125; }
endclass

module tb;
  ShortRange sr;
  CrossOne co;
  Singleton sg;
  Infeasible inf;
  int bad = 0;
  int lo = 0, mid = 0, hi = 0;
  int ok;
  logic [31:0] bits;

  initial begin
    sr = new;
    repeat (20) begin
      if (!sr.randomize() || sr.v < 1.0 || sr.v > 2.0 || sr.k != 7) bad++;
    end
    if (!sr.randomize() with { v >= 1.25; v <= 1.25; }
        || sr.v != 1.25 || sr.k != 7) bad++;
    sr.v = 1.5;
    sr.v.rand_mode(0);
    if (!sr.randomize() || sr.v != 1.5) bad++;
    sr.v.rand_mode(1);

    sg = new;
    if (!sg.randomize() || sg.v != 1.25) bad++;

    inf = new;
    inf.v = 3.5;
    inf.k = 9;
    if (inf.randomize() !== 0 || inf.v != 3.5 || inf.k != 9
        || inf.post_calls != 0) bad++;

    co = new;
    co.srandom(32'h12345);
    repeat (300) begin
      if (!co.randomize()) bad++;
      bits = $shortrealtobits(co.v);
      if (bits == 32'h3f7fffff) lo++;
      else if (bits == 32'h3f800000) mid++;
      else if (bits == 32'h3f800001) hi++;
      else bad++;
    end
    if (lo < 25 || lo > 75 || mid < 110 || mid > 190
        || hi < 65 || hi > 140) begin
      $display("FAIL proportions lo=%0d mid=%0d hi=%0d", lo, mid, hi);
      bad++;
    end

    if (bad == 0) $display("PASS");
    else $fatal(1, "%0d checks failed", bad);
  end
endmodule
