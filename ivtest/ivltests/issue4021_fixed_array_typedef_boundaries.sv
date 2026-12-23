/* Fixed unpacked-array typedef boundaries and typedef aliases
   (IEEE 1800-2017 37.23; IEEE 1800-2023 37.25 details 1, 6, 8-10). */

module issue4021_fixed_array_typedef_boundaries;
  typedef logic [7:0] row_t [2:1];
  typedef row_t matrix_t [3:2];
  typedef matrix_t matrix_alias_t;
  typedef logic [3:0] other_row_t [2:1];
  typedef other_row_t other_matrix_t [3:2];

  matrix_t m;
  matrix_t extra [-1:0];
  matrix_alias_t ma;
  other_matrix_t om;

  initial begin
    m[2][1] = 8'h11;
    extra[-1][3][2] = 8'h22;
    ma[3][2] = 8'h33;
    om[2][1] = 4'h4;
    #1 $probe4021;
    $display("%h %h %h %h", m[2][1], extra[-1][3][2], ma[3][2], om[2][1]);
  end
endmodule
