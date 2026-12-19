module ordered_check;
 bit clk=0; int passes=0, failures=0;
 initial begin repeat(6) #5 clk=~clk; end
 sequence s(local input int value);
   int orig = value;
   (value == 1, value = 2) ##1 (value == 2 && orig == 1);
 endsequence
 assert property (@(posedge clk) s(1)) passes++; else failures++;
 initial begin #16; $display("ORDERED %0d %0d", passes, failures); end
endmodule

module wrap_check;
 bit clk=0; int passes=0, failures=0;
 initial begin repeat(6) #5 clk=~clk; end
 sequence s(local input logic signed [3:0] x);
   (x == 7, x += 1) ##1 (x == -8);
 endsequence
 assert property (@(posedge clk) s(7)) passes++; else failures++;
 initial begin #17; $display("WRAP %0d %0d", passes, failures); end
endmodule

module twostate_check;
 bit clk=0; int passes=0, failures=0;
 initial begin repeat(6) #5 clk=~clk; end
 sequence s(local input bit b);
   (b == 0, b = 1'bx) ##1 (b == 0);
 endsequence
 assert property (@(posedge clk) s(0)) passes++; else failures++;
 initial begin #18; $display("TWOSTATE %0d %0d", passes, failures); end
endmodule

module mutate_check;
 bit clk=0; int passes=0, failures=0; int actual=5;
 initial begin repeat(6) #5 clk=~clk; end
 sequence s(local input int v);
   (v == 5, v = 9) ##1 (v == 9);
 endsequence
 assert property (@(posedge clk) s(actual)) passes++; else failures++;
 initial begin #19; $display("MUTATE %0d %0d %0d", passes, failures, actual); end
endmodule

module overlap_check;
 bit clk=0; int passes=0, failures=0; int actual=1;
 initial begin repeat(6) #5 clk=~clk; end
 sequence s(local input int v);
   (v == 1, v = 2) ##1 (v == 2);
 endsequence
 assert property (@(posedge clk) s(actual)) passes++; else failures++;
 initial begin @(posedge clk); #1 actual=2; #15; $display("OVERLAP %0d %0d", passes, failures); end
endmodule

// IEEE 1800-2017/2023 16.8.2 and 16.10: writes to typed local input
// formals update the per-attempt copy with the formal type's conversion.
module issue4190_sequence_local_input_write;
 ordered_check u1();
 wrap_check u2();
 twostate_check u3();
 mutate_check u4();
 overlap_check u5();
 initial begin #31; $display("DONE"); end
endmodule
