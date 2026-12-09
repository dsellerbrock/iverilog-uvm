module top;
   logic [1:0] x;
   int r;

   task work;
      case (x)
        2'd0: r = 0;
        2'd1: r = 1;
        default: r = 3;
      endcase
      casez (x)
        2'b?1: r = r + 10;
        default: r = -1;
      endcase
   endtask

   initial begin
      x = 2'd1;
      work;
      $check_case_cond;
      $finish(0);
   end
endmodule
