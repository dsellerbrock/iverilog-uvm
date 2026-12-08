// IEEE 1800-2017/2023 21.2.1: only string literal arguments of the display,
// write, strobe and monitor families are format strings. A string variable or
// parameter is a value, even when its contents look like a format.
module issue4359_display_roles;
  string fs = "var %0d|%h";
  parameter string typed_fs = "var %0d|%h";
  string plain = "abc";
  string pct = "a%%b";
  logic [7:0] x = 8'd200;
  parameter [31:0] packed_fs = "var ";
  integer fd;
  reg [8*40-1:0] line;
  integer ignore;

  initial begin
    // The reported case: a string variable is data, not a format.
    $display(fs, x, x);
    // An identical typed string parameter has the same meaning.
    $display(typed_fs, x, x);
    // A string literal remains a format string.
    $display("lit %0d|%h", x, x);
    // An explicit %s consumes the string value.
    $display("<%s>", plain);
    // Several literal arguments are each formats.
    $display("a", "b", x);
    // A packed parameter is an ordinary value: its bits, in decimal.
    $display(packed_fs);
    // An empty display slot prints nothing.
    $display("<", , plain, ">");
    // $strobe samples the live string value at the end of the time slot.
    #1 pct = "c%%d";
    $strobe("strobe ", pct, " done");
    #1;
    // File variants use the same roles.
    fd = $fopen("issue4359_display_roles.out", "w");
    $fdisplay(fd, fs, x);
    $fclose(fd);
    fd = $fopen("issue4359_display_roles.out", "r");
    ignore = $fgets(line, fd);
    $fclose(fd);
    $display("file %0s", line);
    $finish(0);
  end
endmodule
