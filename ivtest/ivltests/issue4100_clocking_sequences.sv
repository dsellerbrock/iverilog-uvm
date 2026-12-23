// Issue #4100: sequence declarations inside named clocking blocks belong to
// that block's VPI name space and each clocking block instance.
interface bus_if(input logic clk);
  logic a;
  sequence member;
    a;
  endsequence
  clocking cb @(posedge clk);
    sequence member;
      a;
    endsequence
  endclocking
  default clocking @(posedge clk);
    sequence hidden;
      a;
    endsequence
  endclocking
endinterface

module issue4100_clocking_sequences;
  logic clk = 0;
  bus_if i1(clk);
  bus_if i2(clk);
  if (1) begin : g
    clocking gcb @(posedge clk);
      sequence gseq(int x);
        x;
      endsequence
    endclocking
  end
  if (0) begin : dead
    clocking dcb @(posedge clk);
      sequence dseq;
        1'b1;
      endsequence
    endclocking
  end
  initial begin
    #1 $seqclk_check;
  end
endmodule
