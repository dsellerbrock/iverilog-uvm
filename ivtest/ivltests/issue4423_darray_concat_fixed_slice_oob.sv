// IEEE 1800-2017/2023 10.10: a fixed-size unpacked array slice is bounded
// by the declared range of the source array.
module issue4423_darray_concat_fixed_slice_oob;

  int src[0:3] = '{10, 20, 30, 40};
  int dest[];

  initial begin
    dest = {src[4:5]};
    $display("%p", dest);
  end

endmodule
