module issue4658_unpacked_array_delay;
  logic [3:0] a [2], b;
  wire logic [3:0] w [2];
  wire [3:0] s;
  assign #5 w = a;
  assign #5 s = b;

  initial begin
    a[0] = 1; a[1] = 2; b = 2;
    #4;
    if (w[0] !== 4'hx || w[1] !== 4'hx || s !== 4'hx)
      $fatal(1, "early at %0t: array %h %h vector %h", $time, w[0], w[1], s);
    #2;
    if (w[0] !== 4'h1 || w[1] !== 4'h2 || s !== 4'h2)
      $fatal(1, "first update at %0t: array %h %h vector %h",
             $time, w[0], w[1], s);
    a[1] = 7; b = 7;
    #4;
    if (w[0] !== 4'h1 || w[1] !== 4'h2 || s !== 4'h2)
      $fatal(1, "second early at %0t: array %h %h vector %h",
             $time, w[0], w[1], s);
    #2;
    if (w[0] !== 4'h1 || w[1] !== 4'h7 || s !== 4'h7)
      $fatal(1, "second update at %0t: array %h %h vector %h",
             $time, w[0], w[1], s);
    $display("PASS");
    $finish;
  end
endmodule
