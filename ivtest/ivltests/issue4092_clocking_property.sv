// Issue #4092: properties declared inside named clocking blocks belong to
// that block's VPI name space, not the enclosing interface scope.
interface bus_if(input logic clk);
  logic a;
  clocking cb1 @(posedge clk);
    property p;
      a;
    endproperty
  endclocking
  clocking cb2 @(posedge clk);
    property p;
      a;
    endproperty
  endclocking
  default clocking @(posedge clk);
    property q;
      a;
    endproperty
  endclocking
endinterface

module issue4092_clocking_property;
  logic clk = 0;
  bus_if i1(clk);
  bus_if i2(clk);
  if (1) begin : g
    bus_if ig(clk);
  end
  if (0) begin : dead
    bus_if ig(clk);
  end
  initial begin
    $prop4092_check;
    $finish;
  end
endmodule
