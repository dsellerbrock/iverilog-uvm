// IEEE 1800-2017 10.10: fixed-array slice inside a concatenation with a
// dynamic-array target contributes its elements in order.
module darray_concat_fixed_slice_test;
  int src[0:3] = '{10,20,30,40};
  int dest[];

  initial begin
    // Basic case: slice contributes elements in order.
    dest = {src[1:2], 99};
    if (dest.size() != 3 || dest[0] != 20 || dest[1] != 30 || dest[2] != 99) begin
      $display("FAIL: darray concat fixed-array slice");
      $fatal(1);
    end

    // Descending slice keeps its source order.
    dest = {src[3:2], 99};
    if (dest.size() != 3 || dest[0] != 40 || dest[1] != 30 || dest[2] != 99) begin
      $display("FAIL: descending slice");
      $fatal(1);
    end

    // Single-element slice.
    dest = {src[0:0], 99};
    if (dest.size() != 2 || dest[0] != 10 || dest[1] != 99) begin
      $display("FAIL: single-element slice");
      $fatal(1);
    end

    // Mixed slices and scalars.
    dest = {src[0:1], 7, src[3:3]};
    if (dest.size() != 4 || dest[0] != 10 || dest[1] != 20 || dest[2] != 7 || dest[3] != 40) begin
      $display("FAIL: mixed slices");
      $fatal(1);
    end

    // Slice as the only operand.
    dest = {src[1:2]};
    if (dest.size() != 2 || dest[0] != 20 || dest[1] != 30) begin
      $display("FAIL: slice-only concatenation");
      $fatal(1);
    end

    $display("PASS: darray concat fixed-array slice");
  end
endmodule
