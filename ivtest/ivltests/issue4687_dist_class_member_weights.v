// IEEE 1800-2017 18.5.4 (2023 18.5.3): legal dist constraints whose weights
// use typed package and class members must compile and randomize.
package p;
  typedef int unsigned uint;
  parameter uint DMax = 32'hffffffff;
  parameter uint DMin = 0;
endpackage

class w;
  rand p::uint value;
endclass

class cfg;
  p::uint top = 10, bot = 10, mid = 80;
endclass

module t;
  import p::*;
  w o = new;
  cfg c = new;
  int ok = 1;
  initial begin
    repeat (4)
      if (!o.randomize() with {
        value dist { DMax :/ c.top, DMin :/ c.bot,
                     [DMin + 1:DMax - 1] :/ c.mid };
      }) ok = 0;
    $display("case1 %0d", ok);
    if (ok == 1) $display("PASSED");
  end
endmodule
