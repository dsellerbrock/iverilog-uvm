// IEEE 1800-2017/2023 20.10: the finish number is the first argument of
// $fatal, and the message roles start after it. A string value is printed
// verbatim even though an identical literal would be a format string.
module issue4360_fatal_offset;
  string msg = "fatal %0d";
  initial begin
    $display("BEFORE");
    $fatal(0, msg, 42);
  end
endmodule
