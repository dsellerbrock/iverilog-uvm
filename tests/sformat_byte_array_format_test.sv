// Regression test for IEEE 1800 §21.3.3: the format expression of $sformat
// and $sformatf may be any integral or string expression whose content is
// the format string. An unpacked byte array is one such integral expression.
//
// Pre-fix: the compile-time VPI check rejected a byte-array format with
// "$sformatf's first argument must be a string or a register" /
// "$sformat's second argument must be a string or a register".
`timescale 1ns/1ps

module top;
  string s, t;
  byte fmt[0:5];
  byte rfmt[5:0];

  initial begin
    fmt[0] = "%"; fmt[1] = "0"; fmt[2] = "d";
    fmt[3] = "|"; fmt[4] = "%"; fmt[5] = "h";

    // $sformatf with a byte-array format.
    s = $sformatf(fmt, 8'd200, 8'd200);
    if (s != "200|c8") begin
      $display("FAIL: $sformatf byte-array format: got \"%s\", expected \"200|c8\"", s);
      $fatal(1, "sformat byte-array format regression");
    end

    // $sformat with a byte-array format (second argument).
    $sformat(t, fmt, 8'd200, 8'd200);
    if (t != "200|c8") begin
      $display("FAIL: $sformat byte-array format: got \"%s\", expected \"200|c8\"", t);
      $fatal(1, "sformat byte-array format regression");
    end

    // Reversed-range byte-array format.  rfmt[5:0] holds the same content
    // as fmt[0:5], stored in reverse order.
    rfmt[5] = "%"; rfmt[4] = "0"; rfmt[3] = "d";
    rfmt[2] = "|"; rfmt[1] = "%"; rfmt[0] = "h";
    s = $sformatf(rfmt, 8'd200, 8'd200);
    if (s != "200|c8") begin
      $display("FAIL: $sformatf reversed-range byte-array format: got \"%s\", expected \"200|c8\"", s);
      $fatal(1, "sformat reversed-range byte-array format regression");
    end

    $display("PASS: $sformat/$sformatf accept an unpacked byte array as format");
    $finish;
  end
endmodule
