/* #3716 part 2 / #4429: a complete multidimensional element path must
   reach the production uvm_hdl_* backdoor, while an incomplete or invalid
   coordinate stays unresolved instead of selecting a flat word. */
module tb;
  logic [7:0] matrix [2:3][1:2];

  initial begin
    matrix[2][1] = 8'h11;
    matrix[2][2] = 8'h22;
    matrix[3][1] = 8'hzz;
    matrix[3][2] = 8'h67;
    #1 $probe3716;
  end
endmodule
