// Issue #3179: instance-array port vpiHighConn must expose the
// per-element bit or part select for split actuals, and the whole
// actual when it is broadcast.
interface bus_if; logic v; modport m(input v); endinterface
module leaf(bus_if b, bus_if.m bm, input wire [1:0] d);
endmodule
module cat(.p({x, y}));
  input wire x, y;
endmodule
module arrc(input wire a);
endmodule
module arr2(input wire [1:0] a);
endmodule
module issue3179_instance_array_highconn;
  bus_if i();
  wire [1:0] w;
  wire e, f;
  wire [1:0] g;
  wire [3:0] h;
  wire b;
  leaf l(i, i, w);
  cat c({e, f});
  arrc ar[1:0](g);
  arr2 a2[1:0](h);
  arrc br[1:0](b);
  initial begin
    #1 $prop3179_check;
    $finish;
  end
endmodule
