// IEEE 1800-2017/2023 21.2.1: the string element of a fixed array is data
// for $display/$write, not a numeric value and not a format string.
module issue4618_fixed_string_array_display;
  string fa[2];
  logic [7:0] x = 8'd200;

  initial begin
    fa[0] = "alpha %0d";
    fa[1] = "beta";
    $display("A=%s", fa[0]);
    $display(fa[0], x);
    $write(fa[1], "|", fa[0], "\n");
    $display("%p", fa);
    $display("%p", fa[0]);
    $display(fa[1]);
  end
endmodule
