/* #4428: uvm_hdl_* must not accept an unpacked array or fall back to one. */
module tb;
  logic [7:0] mem [2:5];
  logic [7:0] word;

  initial begin
    mem[2] = 8'h67;
    mem[3] = 8'h11;
    mem[4] = 8'h22;
    mem[5] = 8'h33;
    word = 8'hA5;
    #1 $probe_uvm_hdl;
  end
endmodule
