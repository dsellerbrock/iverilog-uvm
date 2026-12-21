module issue4191_sva_local_incdec_unassigned;
  logic clk, a;
  sequence invalid_update;
    int local_value;
    (a, local_value++, local_value = 1);
  endsequence
  assert property (@(posedge clk) invalid_update);
endmodule
