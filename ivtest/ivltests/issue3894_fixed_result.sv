module issue3894_fixed_result;
  int dst [2], hit [2], miss [2];
  function automatic int f();
    return 1;
  endfunction
  initial begin
    hit = '{4, 5};
    miss = '{6, 7};
    dst = f() matches .* ? hit : miss;
    if (dst[0] != 4 || dst[1] != 5)
      $fatal(1, "dst=%0d,%0d", dst[0], dst[1]);
    $display("PASSED");
    $finish;
  end
endmodule
