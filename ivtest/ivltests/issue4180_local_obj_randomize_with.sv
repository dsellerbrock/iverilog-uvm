// Issue #4180: IEEE 1800-2017/2023 18.7.1, last bullet: "Given a method call
// obj.randomize() with, the name local::obj shall bind to the scope of the
// randomize() with object class." So local::req.clen in req.randomize() with
// is the same random variable as clen, not fixed caller state.
module issue4180;
  class item;
    rand bit [3:0] clen;
    constraint c { clen inside {[0:12]}; }
  endclass

  class owner;
    item req;
    item other;
    function new();
      req = new;
      other = new;
    endfunction

    function void check();
      bit ok;
      int errors = 0;

      // Both items constrain the same variable, so the solve must fail and
      // the previous value must survive.
      req.clen = 3;
      ok = req.randomize() with { clen == 4'd12; local::req.clen == 4'd3; };
      if (ok !== 0 || req.clen !== 4'd3) begin
        $display("FAILED conflict ok=%0d clen=%0d", ok, req.clen);
        errors = errors + 1;
      end

      // A consistent pair proves local::req.clen is the random variable.
      req.clen = 0;
      ok = req.randomize() with { clen == 4'd12; local::req.clen == 4'd12; };
      if (ok !== 1 || req.clen !== 4'd12) begin
        $display("FAILED agree ok=%0d clen=%0d", ok, req.clen);
        errors = errors + 1;
      end

      // A distinct caller handle stays fixed state, so this solve succeeds.
      other.clen = 3;
      req.clen = 0;
      ok = req.randomize() with { clen == 4'd12; local::other.clen == 4'd3; };
      if (ok !== 1 || req.clen !== 4'd12 || other.clen !== 4'd3) begin
        $display("FAILED distinct ok=%0d clen=%0d other=%0d",
                 ok, req.clen, other.clen);
        errors = errors + 1;
      end

      if (!errors)
        $display("PASSED");
    endfunction
  endclass

  owner o;
  initial begin
    o = new;
    o.check;
  end
endmodule
