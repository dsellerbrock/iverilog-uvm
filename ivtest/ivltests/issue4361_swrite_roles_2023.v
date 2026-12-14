// IEEE 1800-2017/2023 21.3.3: $swrite and its radix variants apply the
// display-list rules to the arguments after the destination. A string
// variable is data, not a format string; only a string literal is a format.
module issue4361_swrite_roles;
  string fs = "%0d";
  string dst;
  reg [8*32-1:0] packed_dst;
  string plain = "abc";

  // A function return variable cannot go to VPI as an output handle, so
  // $swrite must format into a private local and then assign it back.
  function string sw_ret;
    sw_ret = "";
    $swrite(sw_ret, fs, 7);
  endfunction
  function string swh_ret;
    swh_ret = "";
    $swriteh(swh_ret, "%0d", 255);
  endfunction
  function string scope_ret;
    scope_ret = "";
    $swrite(scope_ret, "%m");
  endfunction

  initial begin
    // The reported case: a string variable is data, not a format.
    $swrite(dst, fs, 7);
    $display("var=[%s]", dst);
    // A string literal remains a format string.
    $swrite(dst, "%0d", 9);
    $display("lit=[%s]", dst);
    // An explicit %s prints the string value.
    $swrite(dst, "<%s>", plain);
    $display("str=[%s]", dst);
    // A plain destination still takes the destination role.
    $swrite(packed_dst, "%0d", 11);
    $display("packed=[%0s]", packed_dst);
    // The radix variants share the same display-list rules.
    $swriteb(dst, "%0d", 9);
    $display("b=[%s]", dst);
    $swriteh(dst, "%0d", 255);
    $display("h=[%s]", dst);
    $swriteo(dst, "%0d", 8);
    $display("o=[%s]", dst);
    // $sformat and $sformatf keep their designated-format paths.
    $sformat(dst, fs, 7);
    $display("sformat=[%s]", dst);
    $display("sformatf=[%s]", $sformatf(fs, 7));
    // Function-return destinations use the same display-list roles.
    $display("ret=[%s]", sw_ret());
    $display("reth=[%s]", swh_ret());
    $display("retm=[%s]", scope_ret());
    $finish(0);
  end
endmodule
