// IEEE 1800-2017/2023 10.10: a fixed-size unpacked array slice inside an
// unpacked array concatenation contributes its elements in written order.
module issue4423_darray_concat_fixed_slice;

  int src[0:3] = '{10, 20, 30, 40};
  int dsrc[3:0] = '{40, 30, 20, 10};
  int dest[];

  initial begin
    dest = {src[1:2], 99};
    if (dest.size() != 3 || dest[0] != 20 || dest[1] != 30 || dest[2] != 99)
      $fatal(1, "ascending slice: %p", dest);

    // A written descending range selects its elements in written order.
    dest = {src[3:2], 99};
    if (dest.size() != 3 || dest[0] != 40 || dest[1] != 30 || dest[2] != 99)
      $fatal(1, "descending written range: %p", dest);

    dest = {src[0:0], 99};
    if (dest.size() != 2 || dest[0] != 10 || dest[1] != 99)
      $fatal(1, "single-element slice: %p", dest);

    dest = {src[0:1], 7, src[3:3]};
    if (dest.size() != 4 || dest[0] != 10 || dest[1] != 20
        || dest[2] != 7 || dest[3] != 40)
      $fatal(1, "mixed slice and scalar: %p", dest);

    dest = {src[1:2]};
    if (dest.size() != 2 || dest[0] != 20 || dest[1] != 30)
      $fatal(1, "slice-only concatenation: %p", dest);

    // The same selection works for an array declared descending.
    dest = {dsrc[2:1], 99};
    if (dest.size() != 3 || dest[0] != 30 || dest[1] != 20 || dest[2] != 99)
      $fatal(1, "descending declared array: %p", dest);

    dest = {dsrc[0:0], 5};
    if (dest.size() != 2 || dest[0] != 10 || dest[1] != 5)
      $fatal(1, "descending declared single element: %p", dest);

    $display("PASS");
  end

endmodule
