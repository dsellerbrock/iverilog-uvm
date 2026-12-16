// IEEE 1800-2017/2023 6.22.2, 7.6: the fixed suffix dimensions of an
// associative fixed-matrix pattern item must be equivalent, including width.
typedef int row_t[1:0];
typedef int row3_t[2:0];
typedef int matrix_t[4:2][1:0];
typedef row3_t row3_arr_t[];

class holder4374;
  matrix_t m[int];
endclass

module issue4374_fixed_map_unequal_suffix_fail;
  holder4374 c;
  row3_arr_t d;

  function automatic row3_arr_t make_rows();
    row3_arr_t tmp;
    tmp = new[3];
    return tmp;
  endfunction

  initial begin
    c = new;
    d = new[3];
    c.m = '{7:d};
    c.m = '{8:make_rows()};
  end
endmodule
