module issue3428_sformat_byte_array;
  byte fmt[0:5];
  string s, t;
  task check(input string actual, input string expected);
    if (actual != expected) begin
      $display("FAIL: got [%s], expected [%s]", actual, expected);
      $fatal(1);
    end
  endtask
  initial begin
    fmt[0] = "%"; fmt[1] = "0"; fmt[2] = "d";
    fmt[3] = "|"; fmt[4] = "%"; fmt[5] = "h";
    s = $sformatf(fmt, 8'd200, 8'd200);
    check(s, "200|c8");
    $sformat(t, fmt, 8'd200, 8'd200);
    check(t, "200|c8");
    s = $psprintf(fmt, 8'd200, 8'd200);
    check(s, "200|c8");
    $display("PASSED");
  end
endmodule