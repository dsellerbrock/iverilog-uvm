// Issue #4641: a recursive task, void function or class method with a fixed
// unpacked array argument must not hang in the hidden copy-loop counter.
module issue4641_recursive_uarray_args;
  class box_t;
    int v;
    function new(int q); v = q; endfunction
  endclass

  class worker;
    function automatic void vf_int(int a[2], input int d);
      $display("CMF-int d=%0d a=%0d,%0d", d, a[0], a[1]);
      if (d > 0) vf_int(a, d - 1);
    endfunction
    function automatic void vf_real(real a[2], input int d);
      $display("CMF-real d=%0d a=%g,%g", d, a[0], a[1]);
      if (d > 0) vf_real(a, d - 1);
    endfunction
    function automatic void vf_str(string a[2], input int d);
      $display("CMF-str d=%0d a=%s,%s", d, a[0], a[1]);
      if (d > 0) vf_str(a, d - 1);
    endfunction
    function automatic void vf_box(box_t a[2], input int d);
      $display("CMF-box d=%0d a=%0d,%0d", d,
               a[0] == null ? -1 : a[0].v,
               a[1] == null ? -1 : a[1].v);
      if (d > 0) vf_box(a, d - 1);
    endfunction
    function automatic void vf_vec8(logic [7:0] a[2], input int d);
      $display("CMF-vec8 d=%0d a=%0d,%0d", d, a[0], a[1]);
      if (d > 0) vf_vec8(a, d - 1);
    endfunction
    task automatic t_int(input int a[2], input int d);
      $display("CMT-int d=%0d a=%0d,%0d", d, a[0], a[1]);
      if (d > 0) t_int(a, d - 1);
    endtask
    task automatic t_real(input real a[2], input int d);
      $display("CMT-real d=%0d a=%g,%g", d, a[0], a[1]);
      if (d > 0) t_real(a, d - 1);
    endtask
    task automatic t_str(input string a[2], input int d);
      $display("CMT-str d=%0d a=%s,%s", d, a[0], a[1]);
      if (d > 0) t_str(a, d - 1);
    endtask
    task automatic t_box(input box_t a[2], input int d);
      $display("CMT-box d=%0d a=%0d,%0d", d,
               a[0] == null ? -1 : a[0].v,
               a[1] == null ? -1 : a[1].v);
      if (d > 0) t_box(a, d - 1);
    endtask
    task automatic t_vec8(input logic [7:0] a[2], input int d);
      $display("CMT-vec8 d=%0d a=%0d,%0d", d, a[0], a[1]);
      if (d > 0) t_vec8(a, d - 1);
    endtask
  endclass

  int xi[2];
  real xr[2];
  string xs[2];
  box_t xb[2];
  logic [7:0] xv[2];
  int xio[2];
  int xr_ref[2];
  int xcr[2];
  int xout[2];

  function automatic void vf_int(int a[2], input int d);
    $display("VF-int d=%0d a=%0d,%0d", d, a[0], a[1]);
    if (d > 0) vf_int(a, d - 1);
  endfunction
  function automatic void vf_real(real a[2], input int d);
    $display("VF-real d=%0d a=%g,%g", d, a[0], a[1]);
    if (d > 0) vf_real(a, d - 1);
  endfunction
  function automatic void vf_str(string a[2], input int d);
    $display("VF-str d=%0d a=%s,%s", d, a[0], a[1]);
    if (d > 0) vf_str(a, d - 1);
  endfunction
  function automatic void vf_box(box_t a[2], input int d);
    $display("VF-box d=%0d a=%0d,%0d", d,
             a[0] == null ? -1 : a[0].v,
             a[1] == null ? -1 : a[1].v);
    if (d > 0) vf_box(a, d - 1);
  endfunction
  function automatic void vf_vec8(logic [7:0] a[2], input int d);
    $display("VF-vec8 d=%0d a=%0d,%0d", d, a[0], a[1]);
    if (d > 0) vf_vec8(a, d - 1);
  endfunction

  task automatic tk_int(input int a[2], input int d);
    $display("TK-int d=%0d a=%0d,%0d", d, a[0], a[1]);
    if (d > 0) tk_int(a, d - 1);
  endtask
  task automatic tk_real(input real a[2], input int d);
    $display("TK-real d=%0d a=%g,%g", d, a[0], a[1]);
    if (d > 0) tk_real(a, d - 1);
  endtask
  task automatic tk_str(input string a[2], input int d);
    $display("TK-str d=%0d a=%s,%s", d, a[0], a[1]);
    if (d > 0) tk_str(a, d - 1);
  endtask
  task automatic tk_box(input box_t a[2], input int d);
    $display("TK-box d=%0d a=%0d,%0d", d,
             a[0] == null ? -1 : a[0].v,
             a[1] == null ? -1 : a[1].v);
    if (d > 0) tk_box(a, d - 1);
  endtask
  task automatic tk_vec8(input logic [7:0] a[2], input int d);
    $display("TK-vec8 d=%0d a=%0d,%0d", d, a[0], a[1]);
    if (d > 0) tk_vec8(a, d - 1);
  endtask

  // Direction modes: input, inout, ref and const ref, including a recursive
  // call to a module array actual in the output/inout/const-ref cases.
  function automatic void dir_input(input int a[2], input int d);
    $display("DIR-input d=%0d a=%0d,%0d", d, a[0], a[1]);
    if (d > 0) dir_input(a, d - 1);
  endfunction
  function automatic void dir_output(output int a[2], input int d);
    a[0] = d; a[1] = d + 10;
    $display("DIR-output d=%0d a=%0d,%0d", d, a[0], a[1]);
    if (d > 0) dir_output(xout, d - 1);
  endfunction
  function automatic void dir_inout(inout int a[2], input int d);
    $display("DIR-inout d=%0d a=%0d,%0d", d, a[0], a[1]);
    if (d > 0) dir_inout(xio, d - 1);
  endfunction
  function automatic void dir_ref(ref int a[2], input int d);
    $display("DIR-ref d=%0d a=%0d,%0d", d, a[0], a[1]);
    if (d > 0) dir_ref(a, d - 1);
    else a[1] = 8;
  endfunction
  function automatic void dir_cref(const ref int a[2], input int d);
    $display("DIR-cref d=%0d a=%0d,%0d", d, a[0], a[1]);
    if (d > 0) dir_cref(xcr, d - 1);
  endfunction

  // An input formal that changes its own copy before recursing must leave the
  // caller's array unchanged.
  function automatic void mut_int(int a[2], input int d);
    if (d == 2) a[0] = 99;
    $display("MUT-int d=%0d a=%0d,%0d", d, a[0], a[1]);
    if (d > 0) mut_int(a, d - 1);
  endfunction

  initial begin
    automatic worker w = new;
    xi[0] = 1; xi[1] = 2;
    xr[0] = 1.5; xr[1] = 2.5;
    xs[0] = "aa"; xs[1] = "bb";
    xb[0] = new(11); xb[1] = new(22);
    xv[0] = 8'hA5; xv[1] = 8'h5A;
    xio[0] = 4; xio[1] = 5;
    xr_ref[0] = 6; xr_ref[1] = 7;
    xcr[0] = 12; xcr[1] = 13;
    xout[0] = 0; xout[1] = 0;

    for (int d = 0; d <= 2; d += 2) begin
      vf_int(xi, d); tk_int(xi, d); w.vf_int(xi, d); w.t_int(xi, d);
      vf_real(xr, d); tk_real(xr, d); w.vf_real(xr, d); w.t_real(xr, d);
      vf_str(xs, d); tk_str(xs, d); w.vf_str(xs, d); w.t_str(xs, d);
      vf_box(xb, d); tk_box(xb, d); w.vf_box(xb, d); w.t_box(xb, d);
      vf_vec8(xv, d); tk_vec8(xv, d); w.vf_vec8(xv, d); w.t_vec8(xv, d);
    end

    dir_input(xi, 2);
    dir_output(xout, 2);
    $display("XOUT %0d,%0d", xout[0], xout[1]);
    dir_inout(xio, 2);
    dir_ref(xr_ref, 2);
    dir_cref(xcr, 2);
    mut_int(xi, 2);
    $display("CALLER %0d,%0d", xi[0], xi[1]);
  end
endmodule
