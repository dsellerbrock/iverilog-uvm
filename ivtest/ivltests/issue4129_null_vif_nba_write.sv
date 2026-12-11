// IEEE 1800-2017/2023 25.9: a nonblocking write through a null virtual
// interface is a fatal run-time error.
interface issue4129_write_if;
  logic sig;
endinterface

module issue4129_null_vif_nba_write;
  virtual issue4129_write_if bfm;

  initial begin
    bfm.sig <= 1'b1;
    #1 $display("SURVIVED: nonblocking write");
  end
endmodule
