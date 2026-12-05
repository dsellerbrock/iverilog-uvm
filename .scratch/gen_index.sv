`timescale 1ns/1ps
module top;
  bit [1:0] d=0;
  integer index=0;
  bit woke=0;
  initial begin
    fork
      begin @(posedge d[index]); woke=1; end
      begin
        #1 index=1; d=2'b10;
        #10; if(woke) $display("GEN-FAIL: reevaluated index");
        else begin
          d=2'b11;
          #10; if(!woke) $display("GEN-FAIL: bit0 change missed"); else $display("GEN-PASS");
        end
      end
    join
    $finish;
  end
endmodule
