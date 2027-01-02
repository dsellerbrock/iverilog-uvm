module wrapper;
  leaf i();
  initial $display("B-WRAP");
endmodule
module leaf;
  initial $display("LEAF");
endmodule
module probe;
  initial $display("PROBE-B");
endmodule
