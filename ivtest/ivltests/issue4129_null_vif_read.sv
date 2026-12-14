// IEEE 1800-2017/2023 25.9: reading a component of a null virtual interface
// is a fatal run-time error, not an x value.
interface issue4129_bfm_if(input logic clk);
  logic [7:0] data;
  clocking cb @(posedge clk);
    input data;
  endclocking
  modport mp(input data);
endinterface

module issue4129_null_vif_read;
  virtual issue4129_bfm_if bfm;
  logic [7:0] x;

  initial begin
    x = bfm.data;
    $display("SURVIVED: read %b", x);
  end
endmodule
