// IEEE 1800-2017/2023 23.11: TYPE_IDENTIFIER is allowed in the target-scope
// slot before ':' when the interface type was already declared.
interface itype;
  logic [15:0] data;
endinterface
interface probe #(parameter int P = 0);
  initial $display("PROBE P=%0d", P);
endinterface
module type_top;
  itype ua();
  itype ub1();
  itype ub2();
  initial begin
    #1;
    $display("DONE");
    $finish(0);
  end
  bind itype : ub1 probe #(.P($bits(data))) p();
endmodule
