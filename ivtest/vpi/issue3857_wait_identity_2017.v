module top;
   int n;
   event e;

   task work;
      wait (n > 2) n = n + 1;
      @(e) n = n + 1;
   endtask

   initial begin
      #1 n = 3;
      #1 -> e;
      #2 $check_wait_identity;
      #1 $finish(0);
   end
endmodule
