// IEEE 1800-2017/2023 23.11: a module named by a contained bind is not
// selected as an unrelated automatic top-level root.
module aux;
  initial $display("aux");
endmodule

module dut;
endmodule

module tb;
  dut d();
  bind dut aux a();
  initial begin
    #1;
    $finish(0);
  end
endmodule
