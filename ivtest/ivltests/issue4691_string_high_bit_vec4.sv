module issue4691;
  reg [15:0] x;
  reg [7:0] y;
  reg [31:0] z;
  reg [39:0] w;
  reg [15:0] p;

  initial begin
    x = "\301B";
    y = "\377";
    z = "\200\377A";
    w = "\377\200\001Z\376";
    p = "\201\000";

    $display("%h %h %h %h %h", x, y, z, w, p);
    if (x !== 16'hc142 || y !== 8'hff || z !== 32'h0080ff41 ||
        w !== 40'hff80015afe || p !== 16'h8100)
      $fatal(1, "high-bit string literal loaded incorrectly");
    $display("PASS");
  end
endmodule
