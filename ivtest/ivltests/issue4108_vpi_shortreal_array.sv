module top;
  class holder;
    shortreal m [3:2];
    shortreal c [2:3];
  endclass

  shortreal sa [3:2];
  shortreal copy [2:3];
  shortreal pat [0:1];
  real ra [3:2];
  holder h;
  int idx;
  shortreal s01, sbig;

  task automatic check(real actual, real expected, string what);
    if (actual != expected)
      $fatal(1, "%s: got %.12f expected %.12f", what, actual, expected);
  endtask

  initial begin
    s01 = 0.1;
    sbig = 16777217;
    idx = 3;

    sa[idx] = 0.1;
    #1 sa[2] <= 16777217;
    #1 pat = '{0.1, 16777217};
    copy = sa;
    check(sa[3], s01, "runtime indexed shortreal write");
    check(sa[2], sbig, "shortreal NBA");
    check(pat[0], s01, "shortreal pattern element");
    check(pat[1], sbig, "shortreal pattern rounding");
    check(copy[2], s01, "shortreal whole-array copy");
    check(copy[3], sbig, "shortreal whole-array copy rounding");

    h = new;
    h.m[idx] = 0.1;
    h.m[2] = 16777217;
    h.c = h.m;
    check(h.m[3], s01, "object-backed shortreal write");
    check(h.m[2], sbig, "object-backed shortreal rounding");
    check(h.c[2], s01, "object-backed shortreal copy");
    check(h.c[3], sbig, "object-backed shortreal copy rounding");

    $vpi_write_cases;
    #1 copy = sa;
    check(sa[3], s01, "VPI shortreal write");
    check(sa[2], sbig, "VPI shortreal write rounding");
    check(copy[2], s01, "VPI shortreal copy");
    check(copy[3], sbig, "VPI shortreal copy rounding");
    check(ra[3], 0.1, "fixed real array control");

    $display("PASSED");
    $finish;
  end
endmodule
