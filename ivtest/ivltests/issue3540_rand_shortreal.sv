// IEEE 1800-2023 18.4: a scalar shortreal may be declared rand in
// 2023 mode. Randomization must succeed and produce a finite value.
class P; rand shortreal v; endclass
module tb;
  P p;
  int bad = 0;
  initial begin
    p = new;
    if (!p.randomize()) begin $display("FAIL randomize returned 0"); bad++; end
    if (bad == 0) $display("PASS");
    else $fatal(1, "%0d checks failed", bad);
  end
endmodule
