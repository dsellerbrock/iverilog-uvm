// IEEE 1800-2017 7.4.2 / 10.9: a fixed unpacked-array typedef can be used
// as the target of a typed assignment pattern. The declaration type is
// flattened while the typedef alias is nested; both describe the same
// fixed unpacked-array type and the pattern must be accepted.
module issue4553_nested_typedef_typed_pattern;
  typedef int row_t[2];
  typedef row_t mat_t[2];

  mat_t decl_init = mat_t'{ '{1,2}, '{3,4} };
  mat_t proc_init;

  initial begin
    proc_init = mat_t'{ '{5,6}, '{7,8} };

    if (decl_init[0][0] !== 1 || decl_init[0][1] !== 2 ||
        decl_init[1][0] !== 3 || decl_init[1][1] !== 4) begin
      $display("FAIL decl_init=%p", decl_init);
      $finish(1);
    end
    if (proc_init[0][0] !== 5 || proc_init[0][1] !== 6 ||
        proc_init[1][0] !== 7 || proc_init[1][1] !== 8) begin
      $display("FAIL proc_init=%p", proc_init);
      $finish(1);
    end
    $display("PASSED");
  end
endmodule
