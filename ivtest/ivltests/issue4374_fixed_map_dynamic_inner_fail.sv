// IEEE 1800-2017/2023 6.22.2, 7.6: the faster-varying dimension of an
// associative fixed-matrix pattern item must remain fixed and equivalent.
typedef int row_t[1:0];
typedef int matrix_t[4:2][1:0];
typedef row_t dynrow_t[];
typedef dynrow_t dynrows_t[];

class holder4374;
  matrix_t m[int];
endclass

module issue4374_fixed_map_dynamic_inner_fail;
  holder4374 c;
  dynrows_t dd;

  function automatic dynrows_t make_rows();
    dynrows_t tmp;
    tmp = new[3];
    return tmp;
  endfunction

  initial begin
    c = new;
    dd = new[3];
    c.m = '{7:dd};
    c.m = '{8:make_rows()};
  end
endmodule
