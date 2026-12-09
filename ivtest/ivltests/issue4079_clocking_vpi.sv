// Issue #4079 (part 1/3 of #3582): clocking block declarations are
// scope-owned VPI objects (vpiClockingBlock, IEEE 1800-2017 14.3/37.46,
// 1800-2023 37.48) with per-instance identity. An unnamed declaration is
// iterable but exposes no public name, and an event whose internal name
// looks like a clocking trigger must not become a clocking object.
interface ifc4079(input logic clk);
  logic d;
  clocking cb @(posedge clk);
  endclocking
endinterface

module issue4079_clocking_vpi;
  logic clk = 0;
  always #1 clk = ~clk;

  // A user event with an internal-looking name: it must stay an event.
  event _ivl_cbtrig$decoy;

  // Unnamed (default) declaration: iterable, but no public name.
  default clocking @(posedge clk);
  endclocking

  // Named declaration in the module scope.
  clocking mcb @(posedge clk);
  endclocking

  generate
    if (1) begin : gen
      ifc4079 gi(clk);
    end
    if (0) begin : dead
      ifc4079 di(clk);
    end
  endgenerate

  ifc4079 i1(clk);
  ifc4079 i2(clk);

  initial begin
    @(i1.cb);			// existing itemless clocking use still runs
    $display("CB EVENT");
    $prop4079_check;
    #1 $finish;
  end
endmodule
